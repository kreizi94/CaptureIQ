#include "../src/layout_geometry.hpp"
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
    std::cout<<"Layout geometry tests passed\n";
}
