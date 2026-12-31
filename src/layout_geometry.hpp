#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
namespace clipcore {
// All portrait resolutions are exact 9:16 with even dimensions for encoding.
struct CanvasSize { int width{1080},height{1920}; };
inline CanvasSize portrait_resolution(uint32_t w,uint32_t h){
    if(!w||!h)return {};
    const auto shorter=std::min(w,h);
    const int units=static_cast<int>(std::clamp(std::lround(double(shorter)/18.0),10L,240L));
    return {18*units,32*units};
}
inline bool valid_canvas_size(CanvasSize s){
    return s.width>=180&&s.width<=4320&&s.width%18==0&&s.height==s.width/18*32;
}
struct Rect {
    double x{},y{},w{},h{};
    bool contains(double px,double py) const {
        return px>=x && px<=x+w && py>=y && py<=y+h;
    }
};
inline Rect viewport(double w,double h,double aspect=9.0/16.0) {
    if(w<=0||h<=0||aspect<=0) return {};
    const double cw=std::min(w,h*aspect), ch=cw/aspect;
    return {(w-cw)/2,(h-ch)/2,cw,ch};
}
inline Rect initial_layer(double aspect,std::size_t index) {
    if(!std::isfinite(aspect)||aspect<=0) aspect=16.0/9.0;
    const double w=0.9,h=w*(9.0/16.0)/aspect;
    const double factor=std::min(1.0,0.9/h);
    // First layer below, second above: useful starting layout, freely movable.
    const double height=h*factor;
    const double center=index==0?0.68:index==1?0.22:0.5;
    return {(1-w*factor)/2,std::clamp(center-height/2,0.0,1.0-height),w*factor,height};
}
inline Rect move_layer(Rect r,double dx,double dy) {
    // Permit intentional cropping at edge; leave a reachable part on the canvas.
    r.x=std::clamp(r.x+dx,0.04-r.w,0.96);
    r.y=std::clamp(r.y+dy,0.04-r.h,0.96);
    return r;
}
inline Rect resize_layer(Rect r,double factor) {
    if(!std::isfinite(factor)||factor<=0)return r;
    const double actual=std::clamp(r.w*factor,0.05,3.0)/r.w;
    const double x=r.x+r.w/2,y=r.y+r.h/2;
    r.w*=actual;r.h*=actual;
    r.x=x-r.w/2;r.y=y-r.h/2;
    return move_layer(r,0,0);
}
struct Crop { double left{},top{},right{},bottom{}; };
enum Edge : unsigned { Left=1, Top=2, Right=4, Bottom=8 };
struct Transform { Rect rect; Crop crop; bool stretch{}; };
inline bool valid_transform(const Transform& t) {
    const auto& r=t.rect; const auto& c=t.crop;
    return std::isfinite(r.x)&&std::isfinite(r.y)&&std::isfinite(r.w)&&std::isfinite(r.h)&&
        std::abs(r.x)<=100&&std::abs(r.y)<=100&&r.w>=.001&&r.h>=.001&&r.w<=100&&r.h<=100&&
        std::isfinite(c.left)&&std::isfinite(c.top)&&std::isfinite(c.right)&&std::isfinite(c.bottom)&&
        c.left>=0&&c.top>=0&&c.right>=0&&c.bottom>=0&&c.left+c.right<=.950001&&c.top+c.bottom<=.950001;
}
inline Rect visible_rect(const Transform& t) {
    const auto& r=t.rect; const auto& c=t.crop;
    return {r.x+r.w*c.left,r.y+r.h*c.top,r.w*(1-c.left-c.right),r.h*(1-c.top-c.bottom)};
}
inline Rect intersection(Rect a,Rect b) {
    double x=std::max(a.x,b.x),y=std::max(a.y,b.y);
    return {x,y,std::max(0.0,std::min(a.x+a.w,b.x+b.w)-x),
                std::max(0.0,std::min(a.y+a.h,b.y+b.h)-y)};
}
inline Transform move_transform(Transform t,double dx,double dy){
    auto v=visible_rect(t);
    auto m=move_layer(v,dx,dy);
    t.rect.x+=m.x-v.x;t.rect.y+=m.y-v.y;return t;
}
inline Transform nudge_transform(Transform t,int dx,int dy,CanvasSize size){
    if(!valid_canvas_size(size))return t;
    return move_transform(t,double(dx)/size.width,double(dy)/size.height);
}
// Snap the visible (cropped) rectangle to matching canvas edges and center.
struct SnapResult { Transform transform; int x{-1}, y{-1}; };
inline SnapResult snap_move(Transform t,double dx,double dy,double thresholdX,double thresholdY){
    SnapResult result{move_transform(t,dx,dy)};
    const auto r=visible_rect(result.transform);
    const double xs[]={r.x,r.x+r.w/2,r.x+r.w};
    const double ys[]={r.y,r.y+r.h/2,r.y+r.h};
    const double targets[]={0,.5,1};
    auto nearest=[&](const double* points,double threshold,int& axis){
        double best=threshold,offset=0;
        if(!std::isfinite(threshold)||threshold<=0)return offset;
        for(int i=0;i<3;++i){
            const double delta=targets[i]-points[i];
            if(std::abs(delta)<=best){best=std::abs(delta);offset=delta;axis=i;}
        }
        return offset;
    };
    const double sx=nearest(xs,thresholdX,result.x);
    const double sy=nearest(ys,thresholdY,result.y);
    result.transform.rect.x+=sx;result.transform.rect.y+=sy;
    return result;
}
inline Transform align_transform(Transform t,int horizontal,int vertical){
    const auto r=visible_rect(t);
    if(horizontal>=0&&horizontal<=2)t.rect.x+=(1-r.w)*horizontal/2-r.x;
    if(vertical>=0&&vertical<=2)t.rect.y+=(1-r.h)*vertical/2-r.y;
    return t;
}
inline Transform crop_edges(Transform t,unsigned edges,double dx,double dy) {
    auto& c=t.crop;auto& r=t.rect;
    if(edges&Left)c.left=std::clamp(c.left+dx/r.w,0.0,std::max(0.0,.95-c.right));
    else if(edges&Right)c.right=std::clamp(c.right-dx/r.w,0.0,std::max(0.0,.95-c.left));
    if(edges&Top)c.top=std::clamp(c.top+dy/r.h,0.0,std::max(0.0,.95-c.bottom));
    else if(edges&Bottom)c.bottom=std::clamp(c.bottom-dy/r.h,0.0,std::max(0.0,.95-c.top));
    return t;
}
// Scale uniformly around an anchor in normalized canvas coordinates.
inline Transform scale_transform(Transform t,double factor,double ax,double ay){
    auto& r=t.rect;
    if(!std::isfinite(factor)||factor<=0)return t;
    double minimum=std::max(.03/r.w,.01/r.h);
    double maximum=std::min(8.0/r.w,8.0/r.h);
    if(minimum>maximum)return t;
    double f=std::clamp(factor,minimum,maximum);
    r={ax+(r.x-ax)*f,ay+(r.y-ay)*f,r.w*f,r.h*f};
    return t;
}
// Eight handles stay reachable even when the source extends beyond the canvas.
struct Grip { unsigned edges{}; double x{},y{}; };
inline Grip handle(Rect visible,unsigned edges,double marginX,double marginY){
    Rect r=intersection(visible,{0,0,1,1});
    const double x=edges&Left?r.x:edges&Right?r.x+r.w:r.x+r.w/2;
    const double y=edges&Top?r.y:edges&Bottom?r.y+r.h:r.y+r.h/2;
    return {edges,std::clamp(x,marginX,1-marginX),std::clamp(y,marginY,1-marginY)};
}
inline constexpr unsigned grips[]={Left|Top,Right|Top,Left|Bottom,Right|Bottom,Left,Right,Top,Bottom};
inline unsigned pick_grip(Rect r,double x,double y,double tw,double th,double mx,double my){
    if(intersection(r,{0,0,1,1}).w<=0||intersection(r,{0,0,1,1}).h<=0||tw<=0||th<=0)return 0;
    unsigned best=0;double distance=2;
    for(unsigned e:grips){
        const auto p=handle(r,e,mx,my);
        const double dx=(x-p.x)/tw,dy=(y-p.y)/th;
        const double d=dx*dx+dy*dy;
        if(std::abs(dx)<=1&&std::abs(dy)<=1&&d<distance){
            best=e;distance=d;
        }
    }
    return best;
}
inline Transform resize_grip(Transform t,unsigned edges,double dx,double dy,bool free=false){
    auto v=visible_rect(t);
    const bool horizontal=edges&(Left|Right),vertical=edges&(Top|Bottom);
    double ax=(edges&Left)?v.x+v.w:(edges&Right)?v.x:v.x+v.w/2;
    double ay=(edges&Top)?v.y+v.h:(edges&Bottom)?v.y:v.y+v.h/2;
    double vx=horizontal?((edges&Left)?-v.w:v.w)*9:0;
    double vy=vertical?((edges&Top)?-v.h:v.h)*16:0;
    double denom=vx*vx+vy*vy;
    if(denom<=0)return t;
    if(!free){
        double f=1+(dx*9*vx+dy*16*vy)/denom;
        return scale_transform(t,std::max(.001,f),ax,ay);
    }
    auto& r=t.rect;
    const double fx=horizontal?std::clamp(1+dx*9/vx,.03/r.w,8.0/r.w):1;
    const double fy=vertical?std::clamp(1+dy*16/vy,.01/r.h,8.0/r.h):1;
    r={ax+(r.x-ax)*fx,ay+(r.y-ay)*fy,r.w*fx,r.h*fy};t.stretch=true;
    return t;
}
inline Transform resize_corner(Transform t,unsigned edges,double dx,double dy){
    return resize_grip(t,edges,dx,dy);
}
inline Transform center_transform(Transform t){
    auto v=visible_rect(t);t.rect.x+=.5-v.x-v.w/2;t.rect.y+=.5-v.y-v.h/2;return t;
}
inline Transform fit_transform(Transform t,double sourceAspect,bool fill){
    if(!std::isfinite(sourceAspect)||sourceAspect<=0)return t;
    const auto c=t.crop;
    const double fx=1-c.left-c.right,fy=1-c.top-c.bottom;
    if(fx<=0||fy<=0)return t;
    const double ratio=t.stretch?t.rect.w/t.rect.h:sourceAspect*16.0/9.0;
    const double visibleRatio=ratio*fx/fy;
    if(!std::isfinite(visibleRatio)||visibleRatio<=0)return t;
    double w=1,h=1/visibleRatio;
    if((!fill&&h>1)||(fill&&h<1)){h=1;w=visibleRatio;}
    t.rect={0,0,w/fx,h/fy};return center_transform(t);
}
}
