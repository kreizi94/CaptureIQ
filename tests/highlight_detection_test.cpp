#include "../src/highlight_detection.hpp"
#include <cassert>
#include "../src/analysis_crop.hpp"
int main(){
    using namespace clipcore;
    assert(classifyHud({"Eliminated player"})==HighlightKind::Elimination);
    assert(classifyHud({"Eliminierung","TEAM AUSGELÖSCHT"})==HighlightKind::TeamWipe);
    assert(classifyHud({"eliminated","Team Wipe"})==HighlightKind::TeamWipe);
    assert(classifyHud({"ELIMINATIONS","25 Abschüsse","UNELIMINATED"})==HighlightKind::None);
    auto full=analysisCrop(2560,1440,AnalysisRegion::Full);
    assert(full.outW==960&&full.outH==540);
    auto left=analysisCrop(2560,1440,AnalysisRegion::Left);
    auto right=analysisCrop(2560,1440,AnalysisRegion::Right);
    assert(left.x==0&&right.x+right.w==2560&&left.outW*left.outH<=518400);
    assert(analysisCrop(0,0,AnalysisRegion::Left).outW==0);
    PlayerFeedGate feed({"TestPlayer"});
    assert(feed.accept(1000000000,{"[TAG] TestPlayer OtherPlayer"})==1);
    assert(feed.accept(2000000000,{"TESTPLAYER   OtherPlayer"})==0);
    assert(feed.accept(3000000000,{"OtherPlayer TestPlayer","TestPlayer2 Victim","TestPlayer 24","TestPlayer SCORE 25"})==0);
    assert(feed.accept(4000000000,{"TestPlayer AnotherPlayer"})==1);
    HighlightGate g;
    assert(g.accept(1000000000,HighlightKind::Elimination)==HighlightKind::Elimination);
    assert(g.accept(2000000000,HighlightKind::Elimination)==HighlightKind::None);
    assert(g.accept(2100000000,HighlightKind::None)==HighlightKind::None);
    assert(g.accept(2200000000,HighlightKind::Elimination)==HighlightKind::None);
    assert(g.accept(2300000000,HighlightKind::TeamWipe)==HighlightKind::TeamWipe);
    assert(g.accept(5000000000,HighlightKind::TeamWipe)==HighlightKind::None);
    assert(g.accept(5100000000,HighlightKind::None)==HighlightKind::None);
    assert(g.accept(6000000000,HighlightKind::Elimination)==HighlightKind::Elimination);
}
