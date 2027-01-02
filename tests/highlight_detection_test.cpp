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
    const auto mp=analysisCrop(2560,1440,AnalysisRegion::MultiplayerFeed);
    assert(mp.x==0&&mp.y==576&&mp.w==1075&&mp.h==374&&mp.outW<=960&&mp.outH<400);
    PlayerFeedGate feed({"TestPlayer"});
    // Boxes annotated from the captured Multiplayer feed geometry, anonymized.
    // Own kill: left name and victim are distinct OCR observations.
    const std::vector<OcrBox> kill={
        {"[TAG] TestPIayer",0.055,0.78,0.17,0.062}, {"Victim814",0.39,0.78,0.11,0.060},
        {"Teammate",0.055,0.70,0.20,0.061}, {"OtherPlayer",0.39,0.70,0.15,0.060}};
    assert(feed.accept(1000000000,kill)==1);
    assert(feed.accept(2000000000,{{"TESTPLAYER",0.055,0.78,0.17,0.06},{"Victim814",0.39,0.78,0.11,0.06}})==0);
    // Own death: the player's name is on the other side of the icon.
    assert(feed.accept(3000000000,{{"EnemyName",0.055,0.62,0.19,0.06},{"[TAG] TestPlayer",0.36,0.62,0.17,0.06}})==0);
    // OCR may merge a row, but unrelated rows and numeric scoreboard entries must not count.
    assert(feed.accept(4000000000,{{"[TAG] TestPlayer AnotherPlayer",0.055,0.7,0.50,0.06}})==1);
    assert(feed.accept(5000000000,{{"TestPlayer 24",0.055,0.7,0.50,0.06},{"Enemy",0.055,0.40,0.18,0.06},{"TestPlayer",0.36,0.40,0.20,0.06}})==0);
    assert(feed.accept(6000000000,{{"TestPlayer",0.055,0.7,0.17,0.06},{"WrongRow",0.39,0.83,0.11,0.06}})==0);
    assert(feed.accept(7000000000,kill)==1); // later occurrence after disappearance
    assert(feed.accept(8000000000,{{"TestPlayer",0.4,0.5,0.17,0.06}})==0);
    assert(feed.accept(9000000000,{{"TestPlayer",0.055,0.7,0.17,0.06},{"SCORE 25",0.39,0.7,0.11,0.06}})==0);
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
