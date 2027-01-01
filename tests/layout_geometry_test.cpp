#include "../src/layout_geometry.hpp"
#include "../src/preview_timing.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace clipcore;
int main() {
    auto v=viewport(1000,1000);
    assert(v.w==562.5 && v.h==1000 && v.x==218.75);
    auto r=initial_layer(16.0/9.0,0);
    assert(r.contains(.5,.68));
    auto second=initial_layer(16.0/9.0,1);
    assert(second.y+second.h<r.y);
    auto tall=initial_layer(9.0/16.0,1);
    assert(tall.y>=0&&tall.y+tall.h<=1.00001);
    auto m=move_layer(r,10,10);
    assert(m.x<=.96 && m.y<=.96);
    auto z=resize_layer(r,1.5);
    assert(std::abs(z.w/z.h-r.w/r.h)<1e-8);
    assert(z.contains(.5,.68));
    assert(viewport(0,100).w==0);
    Transform t{{.1,.2,.8,.4},{}};
    assert(valid_transform(t));
    auto c=crop_edges(t,Left|Top,.2,.1);
    auto cv=visible_rect(c);
    assert(std::abs(cv.x-.3)<1e-8 && std::abs(cv.y-.3)<1e-8);
    assert(std::abs(cv.w-.6)<1e-8 && std::abs(cv.h-.3)<1e-8);
    assert(c.rect.x==t.rect.x&&c.rect.w==t.rect.w);
    auto maxCrop=crop_edges(c,Left|Bottom,100,-100);
    assert(valid_transform(maxCrop));
    assert(visible_rect(maxCrop).w>0 && visible_rect(maxCrop).h>0);
    auto uncrop=crop_edges(c,Left|Top,-100,-100);
    assert(uncrop.crop.left==0&&uncrop.crop.top==0);
    auto bigger=resize_corner(c,Right|Bottom,cv.w,cv.h);
    auto bv=visible_rect(bigger);
    assert(std::abs(bv.x-cv.x)<1e-8&&std::abs(bv.y-cv.y)<1e-8);
    assert(std::abs(bv.w-2*cv.w)<1e-8&&std::abs(bv.h-2*cv.h)<1e-8);
    auto opposite=resize_corner(c,Left|Top,-cv.w,-cv.h);
    auto ov=visible_rect(opposite);
    assert(std::abs(ov.x+ov.w-cv.x-cv.w)<1e-8);
    assert(std::abs(ov.y+ov.h-cv.y-cv.h)<1e-8);
    auto moved=move_transform(c,.1,.1);
    assert(std::abs(visible_rect(moved).x-cv.x-.1)<1e-8);
    assert(moved.crop.left==c.crop.left);
    auto clip=intersection({-.4,.2,.8,.5},{0,0,1,1});
    assert(clip.x==0&&std::abs(clip.w-.4)<1e-8);
    assert(intersection({2,2,.5,.5},{0,0,1,1}).w==0);
    auto invalid=t;invalid.crop.left=1;
    assert(!valid_transform(invalid));
    invalid=t;invalid.rect.w=0;
    assert(!valid_transform(invalid));
    Rect oversized{-.5,-.4,2,1.8};
    auto corner=handle(oversized,Left|Top,.02,.02);
    assert(corner.x==.02&&corner.y==.02);
    assert(pick_grip(oversized,.02,.02,.04,.04,.02,.02)==(Left|Top));
    assert(pick_grip(oversized,.5,.98,.04,.04,.02,.02)==Bottom);
    auto edge=resize_grip(t,Right,.4,0);
    assert(std::abs(edge.rect.w-1.2)<1e-8&&std::abs(edge.rect.h-.6)<1e-8);
    auto free=resize_grip(t,Right,.4,0,true);
    assert(free.stretch&&std::abs(free.rect.w-1.2)<1e-8&&free.rect.h==t.rect.h);
    auto fit=visible_rect(fit_transform(t,16.0/9.0,false));
    assert(std::abs(fit.w-1)<1e-8&&fit.h<1);
    auto fill=visible_rect(fit_transform(t,16.0/9.0,true));
    assert(std::abs(fill.h-1)<1e-8&&fill.w>1);
    auto centered=visible_rect(center_transform(c));
    assert(std::abs(centered.x+centered.w/2-.5)<1e-8);
    Transform near{{.005,.305,.4,.4},{}};
    const auto snapped=snap_move(near,0,0,.01,.01);
    assert(snapped.x==0&&snapped.y==1);
    assert(std::abs(snapped.transform.rect.x)<1e-8);
    assert(std::abs(snapped.transform.rect.y-.3)<1e-8);
    const auto disabled=snap_move(near,0,0,0,0);
    assert(disabled.x==-1&&disabled.y==-1&&disabled.transform.rect.x==near.rect.x);
    const auto noSnap=snap_move(near,.1,.1,.01,.01);
    assert(noSnap.x==-1&&noSnap.y==-1);
    const auto aligned=align_transform(c,2,2);
    const auto av=visible_rect(aligned);
    assert(std::abs(av.x+av.w-1)<1e-8&&std::abs(av.y+av.h-1)<1e-8);
    assert(aligned.crop.left==c.crop.left&&aligned.rect.w==c.rect.w);
    auto hAligned=align_transform(c,1,-1);
    assert(std::abs(visible_rect(hAligned).x+cv.w/2-.5)<1e-8&&hAligned.rect.y==c.rect.y);
    const auto hd=portrait_resolution(1920,1080);
    const auto qhd=portrait_resolution(2560,1440);
    const auto uhd=portrait_resolution(3840,2160);
    assert(hd.width==1080&&hd.height==1920);
    assert(qhd.width==1440&&qhd.height==2560);
    assert(uhd.width==2160&&uhd.height==3840);
    assert(portrait_resolution(1440,2560).width==1440);
    assert(portrait_resolution(0,0).width==1080);
    const auto odd=portrait_resolution(1366,767);
    assert(valid_canvas_size(odd)&&odd.width%2==0&&odd.height%2==0);
    assert(!valid_canvas_size({1440,1920}));
    auto n=nudge_transform(t,1,-10,qhd);
    assert(std::abs((n.rect.x-t.rect.x)*qhd.width-1)<1e-8);
    assert(std::abs((n.rect.y-t.rect.y)*qhd.height+10)<1e-8);
    PreviewFrameGate gate;
    // 60fps exact cadence: every distinct OBS tick accepted, extras ignored.
    for(uint64_t i=0;i<600;++i){
        const auto stamp=1000000000ULL+i*(1000000000ULL/60);
        assert(gate.accept(stamp));
        assert(!gate.accept(stamp)); // separate OBS video mix, same tick
    }
    gate.reset();
    for(uint64_t i=0;i<60;++i)assert(gate.accept(i*(1000000000ULL/30)));
    gate.reset();
    int accepted=0;
    for(uint64_t i=0;i<1200;++i)if(gate.accept(i*(1000000000ULL/120)))++accepted;
    assert(accepted>=599&&accepted<=601);
    gate.reset();accepted=0;
    for(uint64_t i=0;i<750;++i)if(gate.accept(i*(1000000000ULL/75)))++accepted;
    assert(accepted>=599&&accepted<=601);
    assert(gate.accept(1)); // new render clock after profile/video reset
    assert(!gate.accept(1));
    std::cout<<"Layout geometry and preview timing tests passed\n";
}
