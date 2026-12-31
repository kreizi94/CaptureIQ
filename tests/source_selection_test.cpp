#include "../src/source_selection.hpp"
#include <cassert>
#include <iostream>
using namespace clipcore;
int main() {
    SourceSelection s;
    Input a{"A","Shure MV7","audio",true,false}, b{"B","Kamera","video",false,true};
    assert(s.update({a,a,b,{"","invalid","",true,false}}));
    assert(s.inputs().size()==2);
    assert(!s.choice("A").record);
    assert(s.set("A",{true,true,true}));
    assert(!s.update({b,a}));
    a.name="Mikrofon";
    assert(s.update({a,b}));
    assert(s.choice("A").replay);
    assert(s.update({b}));
    assert(!s.choice("A").record);
    assert(!s.set("A",{true,true,true}));
    assert(s.update({{"C","Mikrofon","audio",true,false},b}));
    assert(!s.choice("C").record);
    std::cout<<"Source selection tests passed\n";
}
