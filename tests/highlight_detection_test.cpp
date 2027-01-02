#include "../src/highlight_detection.hpp"
#include <cassert>
int main(){
    using namespace clipcore;
    assert(classifyHud({"Eliminated player"})==HighlightKind::Elimination);
    assert(classifyHud({"Eliminierung","TEAM AUSGELÖSCHT"})==HighlightKind::TeamWipe);
    assert(classifyHud({"eliminated","Team Wipe"})==HighlightKind::TeamWipe);
    assert(classifyHud({"ELIMINATIONS","25 Abschüsse","UNELIMINATED"})==HighlightKind::None);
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
