#include "../src/output_mode.hpp"
#include <cassert>
int main(){
    using namespace clipcore;
    assert(follows_obs(output_mode(0))&&!manual_controls(output_mode(0)));
    assert(!follows_obs(output_mode(1))&&manual_controls(output_mode(1)));
    assert(!follows_obs(output_mode(2))&&!manual_controls(output_mode(2)));
    assert(output_mode(-1)==OutputMode::Automatic);
    assert(output_mode(99)==OutputMode::Automatic);
}
