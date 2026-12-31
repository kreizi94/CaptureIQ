#include "../src/replay.hpp"
#include <cassert>
#include <iostream>
using namespace clipcore;
int main() {
    Session s;
    assert(!s.can_export({0, 10}));
    s.add_source({"game-uuid", "Capture-Card-Gerät", "gameplay", true, true, true});
    s.add_source({"cam-uuid", "Sony ZV-E10", "facecam", true, true, true});
    s.add_source({"overlay-uuid", "Overlay", "graphic", false, false, false});
    s.note_available("game-uuid", {0, 100});
    assert(!s.can_export({10, 30})); // missing camera
    s.note_available("cam-uuid", {10, 30});
    s.note_available("cam-uuid", {40, 100});
    assert(s.can_export({10, 30}));
    assert(!s.can_export({20, 50})); // camera gap
    s.note_available("cam-uuid", {30, 40});
    assert(s.can_export({20, 50})); // adjacent intervals merge
    s.rename("cam-uuid", "Kamera");
    assert(s.source("cam-uuid").name == "Kamera");
    assert(s.can_export({20, 50})); // names don't affect identity
    s.evict_before(30);
    assert(!s.can_export({20, 50}));
    assert(s.can_export({30, 50}));
    assert(!s.can_export({50, 50}));
    try { s.note_available("overlay-uuid", {0, 10}); assert(false); }
    catch (const std::invalid_argument&) {}
    try { s.add_source({"cam-uuid","Duplicate","facecam",true,true,true}); assert(false); }
    catch (const std::invalid_argument&) {}
    std::cout << "Replay metadata tests passed\n";
}
