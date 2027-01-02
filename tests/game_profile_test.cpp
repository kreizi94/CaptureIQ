#include "../src/game_profile.hpp"
#include <cassert>
int main(){
 using namespace clipcore;
 assert(gameProfile({"CALL OF DUTY","MULTIPLAYER"})==GameProfile::CodMultiplayer);
 assert(gameProfile({"WARZONE"})==GameProfile::CodWarzone);
 assert(gameProfile({"BATTLEFIELD 6"})==GameProfile::Battlefield);
 assert(gameProfile({"MULTIPLAYER"})==GameProfile::Unknown);
 assert(gameProfile({"BATTLEFIELD","WARZONE"})==GameProfile::Unknown);
 GameProfileGate gate;
 assert(gate.observe(GameProfile::CodWarzone)==GameProfile::Unknown);
 assert(gate.observe(GameProfile::CodWarzone)==GameProfile::CodWarzone);
 assert(gate.observe(GameProfile::Unknown)==GameProfile::CodWarzone);
 assert(gate.observe(GameProfile::Battlefield)==GameProfile::CodWarzone);
 assert(gate.observe(GameProfile::Battlefield)==GameProfile::Battlefield);
}
