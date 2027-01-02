#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>
namespace clipcore {
enum class HighlightKind { None, Elimination, TeamWipe };
inline std::string normalizeHud(std::string text){
    for(char& c:text)if(c>='a'&&c<='z')c=char(c-'a'+'A');
    return text;
}
inline bool hudWord(const std::string& line,const std::string& phrase){
    auto word=[](unsigned char c){return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c>=128;};
    for(size_t p=line.find(phrase);p!=std::string::npos;p=line.find(phrase,p+1)){
        if((p==0||!word(line[p-1]))&&(p+phrase.size()==line.size()||!word(line[p+phrase.size()])))return true;
    }
    return false;
}
inline HighlightKind classifyHud(const std::vector<std::string>& lines){
    auto result=HighlightKind::None;
    for(const auto& raw:lines){
        auto line=normalizeHud(raw);
        if(hudWord(line,"TEAM WIPE")||hudWord(line,"SQUAD WIPED")||hudWord(line,"TEAM AUSGELÖSCHT")||
           hudWord(line,"TEAM AUSGELöSCHT")||hudWord(line,"TEAM ELIMINIERT"))return HighlightKind::TeamWipe;
        if(hudWord(line,"ELIMINATED")||hudWord(line,"ELIMINATION")||hudWord(line,"ELIMINIERT")||
           hudWord(line,"ELIMINIERUNG"))result=HighlightKind::Elimination;
    }
    return result;
}
// Persistent HUD banners are reported once. One absent sample re-arms a
// candidate, with a short cooldown to avoid OCR flicker creating duplicates.
class HighlightGate {
    HighlightKind previous_=HighlightKind::None;
    uint64_t last_{};
    bool marked_{};
public:
    HighlightKind accept(uint64_t timestamp,HighlightKind kind){
        if(marked_&&timestamp<last_){previous_=HighlightKind::None;marked_=false;}
        if(kind==HighlightKind::None){previous_=kind;return kind;}
        const bool changed=kind!=previous_;
        previous_=kind;
        if(!changed)return HighlightKind::None;
        if(marked_&&timestamp-last_<1500000000ULL&&kind!=HighlightKind::TeamWipe)return HighlightKind::None;
        if(marked_&&timestamp-last_<1500000000ULL&&kind==HighlightKind::TeamWipe&&lastKind_==kind)return HighlightKind::None;
        marked_=true;last_=timestamp;lastKind_=kind;return kind;
    }
private:
    HighlightKind lastKind_=HighlightKind::None;
};
}
