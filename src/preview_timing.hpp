#pragma once
#include <cstdint>
namespace clipcore {
// A timestamp belongs to an OBS video tick, not to an individual mix.
// Preserve the phase at high frame rates and avoid a 40ms wall-clock gate
// quantizing a 60fps source down to 20fps.
class PreviewFrameGate {
    static constexpr uint64_t interval=1000000000ULL/60;
    uint64_t seen_{},due_{};
    bool initialized_{};
public:
    void reset(){initialized_=false;seen_=due_=0;}
    bool accept(uint64_t time){
        if(!initialized_||time<seen_){
            initialized_=true;seen_=time;due_=time+interval;return true;
        }
        if(time==seen_)return false;
        seen_=time;
        if(time<due_)return false;
        // Don't try to catch up after a long pause or dropped video frame.
        due_=time-due_>=interval?time+interval:due_+interval;
        return true;
    }
};
}
