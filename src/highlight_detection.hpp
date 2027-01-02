#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <functional>
#include <cctype>
#include <utility>
#include <cmath>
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
// OCR geometry in top-left normalized image coordinates. Separate text boxes
// on both sides of a weapon icon are common in the actual game feed.
struct OcrBox {std::string text;double x{},y{},w{},h{};};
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
inline std::string withoutClan(std::string s){
    s=compactFeed(std::move(s));
    if(!s.empty()&&s[0]=='['){const auto end=s.find(']');if(end!=std::string::npos)s=compactFeed(s.substr(end+1));}
    return s;
}
inline std::string feedKey(const std::string& s){
    std::string k;
    for(unsigned char c:normalizeHud(s))if((c>='A'&&c<='Z')||(c>='0'&&c<='9'))k+=char(c);
    return k;
}
inline unsigned editDistance(const std::string& a,const std::string& b){
    std::vector<unsigned> row(b.size()+1),next(b.size()+1);
    for(unsigned j=0;j<row.size();++j)row[j]=j;
    for(unsigned i=1;i<=a.size();++i){next[0]=i;for(unsigned j=1;j<=b.size();++j)
        next[j]=std::min({row[j]+1,next[j-1]+1,row[j-1]+unsigned(a[i-1]!=b[j-1])});row.swap(next);}
    return row.back();
}
inline bool nearName(const std::string& a,const std::string& b){
    if(a.empty()||b.empty())return false;
    if(a==b)return true;
    const auto n=std::min(a.size(),b.size());
    if(n<6||a.size()>64||b.size()>64)return false;
    // Conservative fuzzy match: one OCR error for names >=6, two >=10.
    return editDistance(a,b)<=(n>=10?2u:1u);
}
inline bool plausibleVictim(const std::string& s){
    const auto key=feedKey(s);
    if(key.size()<3||key.size()>64||!std::any_of(key.begin(),key.end(),[](char c){return c>='A'&&c<='Z';}))return false;
    const auto line=normalizeHud(s);
    for(const auto* word:{"LEVEL","PUNKTE","SCORE","ABSCHÜSSE","KILLS","SPIELER","ELIMINIERUNGEN","TODESFÄLLE","RUNDE"})if(hudWord(line,word))return false;
    return true;
}
class PlayerFeedGate {
    struct Seen {std::string victim;uint64_t time{};};
    std::vector<Seen> seen_;
    std::vector<std::string> names_;
    bool player(const std::string& raw)const{
        const auto plain=feedKey(withoutClan(raw)),full=feedKey(raw);
        return std::any_of(names_.begin(),names_.end(),[&](const auto& n){return nearName(plain,n)||nearName(full,n);});
    }
    bool countVictim(uint64_t timestamp,const std::string& victim){
        auto key=feedKey(withoutClan(victim));if(!plausibleVictim(victim)||player(victim)||key.empty())return false;
        auto it=std::find_if(seen_.begin(),seen_.end(),[&](const Seen& s){return nearName(s.victim,key);});
        if(it!=seen_.end()){it->time=timestamp;return false;}
        if(seen_.size()>=64)seen_.erase(seen_.begin());
        seen_.push_back({std::move(key),timestamp});return true;
    }
    // If Vision emits one combined observation, isolate the first name at a
    // word boundary; do not treat a victim to the right as a killer.
    std::string joinedVictim(const std::string& raw)const{
        const auto s=withoutClan(raw);
        for(size_t p=s.find(' ');p!=std::string::npos;p=s.find(' ',p+1)){
            if(player(s.substr(0,p))){auto rest=compactFeed(s.substr(p+1));if(plausibleVictim(rest))return rest;}
            if(p>64)break;
        }
        return {};
    }
public:
    explicit PlayerFeedGate(std::vector<std::string> names){
        for(auto& n:names){auto plain=feedKey(withoutClan(n));auto full=feedKey(n);if(plain.size()>=3)names_.push_back(std::move(plain));if(full.size()>=3&&std::find(names_.begin(),names_.end(),full)==names_.end())names_.push_back(std::move(full));}
    }
    unsigned accept(uint64_t timestamp,const std::vector<OcrBox>& boxes){
        seen_.erase(std::remove_if(seen_.begin(),seen_.end(),[&](const Seen& s){return timestamp<s.time||timestamp-s.time>4000000000ULL;}),seen_.end());
        unsigned count=0;
        for(const auto& left:boxes){
            // In a configured HUD crop the killer begins near the crop's outside edge.
            if(left.x<0||left.x>0.15||left.w<=0||left.h<=0||left.h>0.16)continue;
            if(player(left.text)){
                const OcrBox* best=nullptr;
                for(const auto& right:boxes){
                    const double gap=right.x-(left.x+left.w);
                    if(gap<0.015||gap>0.38||right.h<=0||right.h>0.16||!plausibleVictim(right.text))continue;
                    if(std::abs((left.y+left.h/2)-(right.y+right.h/2))>0.55*std::max(left.h,right.h))continue;
                    if(!best||right.x<best->x)best=&right;
                }
                if(best&&countVictim(timestamp,best->text))++count;
            }else if(auto victim=joinedVictim(left.text);!victim.empty()&&countVictim(timestamp,victim))++count;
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
