#include "../src/performance.hpp"
#include <cassert>
#include <iostream>
int main(){
    clipcore::SnapshotCache<int> cache;
    int builds=0;
    auto make=[&]{return ++builds;};
    auto first=cache.get(make);
    for(int i=0;i<10000;++i)assert(cache.get(make)==first);
    assert(builds==1);
    cache.invalidate();auto second=cache.get(make);
    assert(builds==2&&*first==1&&*second==2&&first!=second);
    clipcore::PerformanceMonitor m;
    assert(!m.sample({1000,10,1000,10}).valid);
    assert(!m.sample({1180,12,1180,14}).warning); // one spike
    assert(m.sample({1360,14,1360,18}).warning);  // sustained
    assert(m.sample({1540,14,1540,18}).warning);
    assert(m.sample({1720,14,1720,18}).warning);
    assert(!m.sample({1900,14,1900,18}).warning);
    assert(!m.sample({0,0,0,0}).valid); // reset counters
    assert(!m.sample({180,0,180,0}).warning);
    m.reset();assert(!m.sample({360,0,360,0}).valid);
    std::cout<<"Snapshot reuse and performance hysteresis tests passed\n";
}
