#include "../src/frame_rate.hpp"
#include <cassert>
int main(){
    using namespace clipcore;
    assert(frame_divisor({60,1},{30,1})==2);
    assert(frame_divisor({120,1},{24,1})==5);
    assert(frame_divisor({60,1},{24,1})==0);
    assert(frame_divisor({60,1},{120,1})==0);
    assert(same_rate(divided({60000,1001},2),{30000,1001}));
    assert(frame_divisor({60000,1001},{30000,1001})==2);
    assert(frame_divisor({60000,1001},{30,1})==0);
    assert(!divided({60,1},0).valid());
    assert(!frame_divisor({},{30,1}));
}
