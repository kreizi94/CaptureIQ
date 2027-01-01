#pragma once
#include <cstdint>
#include <memory>
#include <utility>
namespace clipcore {
// Caller owns synchronization. Immutable snapshots remain alive for in-flight renders.
template<class T> class SnapshotCache {
    mutable std::shared_ptr<const T> value_;
public:
    void invalidate(){value_.reset();}
    template<class Factory> std::shared_ptr<const T> get(Factory make) const {
        if(!value_)value_=std::make_shared<const T>(make());
        return value_;
    }
};
struct FrameCounters {uint64_t rendered{},lagged{},encoded{},skipped{};};
struct LoadSample {double renderPercent{},encodePercent{};bool valid{},warning{};};
// Compare interval deltas rather than lifetime totals; debounce transient spikes.
class PerformanceMonitor {
    FrameCounters previous_{};
    bool initialized_{},warning_{};
    unsigned bad_{},good_{};
public:
    void reset(){*this=PerformanceMonitor{};}
    LoadSample sample(FrameCounters now){
        const auto old=previous_;previous_=now;
        if(!initialized_||now.rendered<old.rendered||now.lagged<old.lagged||now.encoded<old.encoded||now.skipped<old.skipped){
            reset();previous_=now;initialized_=true;return {};
        }
        const auto rendered=now.rendered-old.rendered,encoded=now.encoded-old.encoded;
        if(!rendered&&!encoded)return {0,0,false,warning_};
        const double render=rendered?100.0*(now.lagged-old.lagged)/rendered:0;
        const double encode=encoded?100.0*(now.skipped-old.skipped)/encoded:0;
        if(render>=1.0||encode>=1.0){good_=0;if(bad_<2)++bad_;if(bad_>=2)warning_=true;}
        else if(render<0.25&&encode<0.25){bad_=0;if(good_<3)++good_;if(good_>=3)warning_=false;}
        else{bad_=good_=0;}
        return {render,encode,true,warning_};
    }
};
}
