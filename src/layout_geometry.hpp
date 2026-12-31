#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
namespace clipcore {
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
struct Transform { Rect rect; Crop crop; };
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
inline Transform resize_corner(Transform t,unsigned edges,double dx,double dy){
    auto v=visible_rect(t);
    double ax=(edges&Left)?v.x+v.w:v.x, ay=(edges&Top)?v.y+v.h:v.y;
    double vx=((edges&Left)?-v.w:v.w)*1080,vy=((edges&Top)?-v.h:v.h)*1920;
    double denom=vx*vx+vy*vy;
    if(denom<=0)return t;
    double f=1+(dx*1080*vx+dy*1920*vy)/denom;
    return scale_transform(t,std::max(.001,f),ax,ay);
}

}
