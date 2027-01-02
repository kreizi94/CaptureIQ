#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <functional>
#include <cctype>
#include <utility>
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
// A deliberately conservative extra signal: OCR line begins with the
// configured player name and contains another nonnumeric token afterwards.
// This is a candidate, not proof of a kill (weapon icons are not parsed).
inline std::string compactFeed(std::string text){
    text=normalizeHud(std::move(text));
    std::string result;bool space=false;
    for(unsigned char c:text){
        if(std::isspace(c)){space=!result.empty();continue;}
        if(space){result+=' ';space=false;}
        result+=char(c);
    }
    return result;
}
class PlayerFeedGate {
    struct Seen {size_t hash{};uint64_t time{};};
    std::vector<Seen> seen_;
    std::vector<std::string> names_;
public:
    explicit PlayerFeedGate(std::vector<std::string> names){
        for(auto& n:names){auto v=compactFeed(n);if(v.size()>=3)names_.push_back(std::move(v));}
    }
    unsigned accept(uint64_t timestamp,const std::vector<std::string>& lines){
        seen_.erase(std::remove_if(seen_.begin(),seen_.end(),[&](const Seen& s){
            return timestamp<s.time||timestamp-s.time>12000000000ULL;
        }),seen_.end());
        unsigned count=0;
        for(const auto& raw:lines){
            auto line=compactFeed(raw);
            auto plain=line;
            if(!plain.empty()&&plain[0]=='['){
                const auto end=plain.find(']');
                if(end!=std::string::npos)plain=compactFeed(plain.substr(end+1));
            }
            for(const auto& name:names_){
                const auto& candidate=line.compare(0,name.size(),name)==0?line:plain;
                if(candidate.compare(0,name.size(),name)!=0||candidate.size()<=name.size()||candidate[name.size()]!=' ')continue;
                const auto rest=candidate.substr(name.size()+1);
                if(rest.size()<3||!std::any_of(rest.begin(),rest.end(),[](char c){return c>='A'&&c<='Z';}))continue;
                if(hudWord(rest,"LEVEL")||hudWord(rest,"PUNKTE")||hudWord(rest,"SCORE")||hudWord(rest,"ABSCHÜSSE")||hudWord(rest,"KILLS"))continue;
                const auto hash=std::hash<std::string>{}(plain);
                auto it=std::find_if(seen_.begin(),seen_.end(),[&](const Seen& s){return s.hash==hash;});
                if(it!=seen_.end())it->time=timestamp;
                else{
                    if(seen_.size()>=64)seen_.erase(seen_.begin());
                    seen_.push_back({hash,timestamp});++count;
                }
                break;
            }
        }
        return count;
    }
};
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
