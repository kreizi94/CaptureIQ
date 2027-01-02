#include "../src/preview_reuse.hpp"
#include <cassert>
#include <iostream>
int main(){
    using namespace clipcore;
    PreviewReuse state;
    int a=0,b=0;
    assert(state.choose(1,&a,true)==PreviewPath::Direct);
    state.mark(100,&b);
    assert(state.choose(100,&a,true)==PreviewPath::Wait);
    assert(state.choose(100,&b,true)==PreviewPath::Reuse);
    assert(state.choose(100,&b,false)==PreviewPath::Direct);
    assert(state.choose(100+16666666,&b,true)==PreviewPath::Wait);
    assert(state.choose(250000100,&b,true)==PreviewPath::Direct);
    assert(state.choose(99,&b,true)==PreviewPath::Direct);
    state.mark(300000000,nullptr);
    assert(state.choose(300000001,&a,true)==PreviewPath::Direct);
    std::cout<<"Preview reuse identity, tick freshness and fallback tests passed\n";
}
