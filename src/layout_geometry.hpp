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
}
