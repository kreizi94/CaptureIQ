#include "../src/source_selection.hpp"
#include <cassert>
#include <iostream>
using namespace clipcore;
int main() {
    SourceSelection s;
    Input a{"A","Shure MV7","audio",true,false}, b{"B","Kamera","video",false,true};
    assert(s.update({a,a,b,{"","invalid","",true,false}}));
    assert(s.inputs().size()==2);
    assert(!s.selected("A"));
    assert(s.set("A",true));
    assert(!s.update({b,a}));
    a.name="Mikrofon";
    assert(s.update({a,b}));
    assert(s.selected("A"));
    assert(s.update({b}));
    assert(!s.selected("A"));
    assert(!s.set("A",true));
    assert(s.update({{"C","Mikrofon","audio",true,false},b}));
    assert(!s.selected("C"));
    assert(s.set("B",true));
    assert(s.selected("B"));
    assert(s.set("B",false));
    assert(!s.selected("B"));
    std::cout<<"Source selection tests passed\n";
}
