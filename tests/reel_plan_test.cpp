#include "../src/reel_plan.hpp"
#include <cassert>
int main(){
 using namespace clipcore;
 const auto ns=[](unsigned s){return uint64_t(s)*1000000000ULL;};
 assert(matureMarkers({ns(10)},ns(17)).empty());
 assert(matureMarkers({ns(10)},ns(18)).size()==1);
 assert(matureMarkers({ns(10),ns(38)},ns(40))==std::vector<uint64_t>{ns(10)});
 assert(matureMarkers({ns(10)},ns(100)).empty());
 auto v=planReels({ns(8),ns(91),ns(100),ns(100),ns(150),ns(210)},ns(200),120);
 assert(v.size()==2);assert(v[0].start==0&&v[0].end==28&&v[0].lastMarker==ns(100));
 assert(v[1].start==58&&v[1].end==78);
 auto longFight=planReels({ns(30),ns(45),ns(60),ns(75),ns(90)},ns(100),100);
 for(size_t i=1;i<longFight.size();++i)assert(longFight[i].start>=longFight[i-1].end);
 assert(planReels({ns(10)},0,30).empty());assert(planReels({ns(10)},ns(100),30).empty());
 auto edge=planReels({ns(100)},ns(100),15);assert(edge.size()==1&&edge[0].start==3&&edge[0].end==15);
}
