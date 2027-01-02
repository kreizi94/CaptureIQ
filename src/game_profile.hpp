#pragma once
#include "highlight_detection.hpp"
#include <vector>
namespace clipcore {
enum class GameProfile {Unknown, CodMultiplayer, CodWarzone, Battlefield};
inline GameProfile gameProfile(const std::vector<std::string>& lines){
    bool mp=false,wz=false,bf=false,cod=false;
    for(const auto& raw:lines){
        auto s=normalizeHud(raw);
        wz |= hudWord(s,"WARZONE")||hudWord(s,"EINFACHE WIEDERAUFERSTEHUNG")||hudWord(s,"RESURGENCE");
        bf |= hudWord(s,"BATTLEFIELD");
        cod |= hudWord(s,"CALL OF DUTY")||hudWord(s,"MODERN WARFARE")||hudWord(s,"BLACK OPS");
        mp |= hudWord(s,"MULTIPLAYER")||hudWord(s,"MEHRSPIELER");
    }
    const bool multiplayer=cod&&mp;
    if(int(wz)+int(bf)+int(multiplayer)!=1)return GameProfile::Unknown;
    return wz?GameProfile::CodWarzone:bf?GameProfile::Battlefield:GameProfile::CodMultiplayer;
}
inline bool supported(GameProfile p){return p==GameProfile::CodMultiplayer||p==GameProfile::CodWarzone;}
class GameProfileGate {
    GameProfile active_=GameProfile::Unknown,candidate_=GameProfile::Unknown;
    unsigned confirmations_{};
public:
    GameProfile active()const{return active_;}
    GameProfile observe(GameProfile p){
        if(p==GameProfile::Unknown||p==active_){candidate_=GameProfile::Unknown;confirmations_=0;return active_;}
        if(p!=candidate_){candidate_=p;confirmations_=1;}
        else if(++confirmations_>=2){active_=p;candidate_=GameProfile::Unknown;confirmations_=0;}
        return active_;
    }
};
}
