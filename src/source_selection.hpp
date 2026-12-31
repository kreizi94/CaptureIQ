#pragma once
#include <map>
#include <string>
#include <vector>
#include <algorithm>
namespace clipcore {
struct Input {
    std::string uuid, name, kind;
    bool audio{}, video{};
    bool operator==(const Input& o) const {
        return uuid==o.uuid && name==o.name && kind==o.kind && audio==o.audio && video==o.video;
    }
};
struct Choice { bool record{}, analyze{}, replay{}; };
class SourceSelection {
    std::vector<Input> inputs_;
    std::map<std::string, Choice> choices_;
public:
    bool update(std::vector<Input> inputs) {
        inputs.erase(std::remove_if(inputs.begin(),inputs.end(),[](const Input& i){
            return i.uuid.empty() || (!i.audio && !i.video);
        }),inputs.end());
        std::sort(inputs.begin(),inputs.end(),[](const Input& a,const Input& b){
            return a.uuid < b.uuid;
        });
        inputs.erase(std::unique(inputs.begin(),inputs.end(),[](const Input& a,const Input& b){
            return a.uuid==b.uuid;
        }),inputs.end());
        std::sort(inputs.begin(),inputs.end(),[](const Input& a,const Input& b){
            return a.name==b.name ? a.uuid<b.uuid : a.name<b.name;
        });
        if (inputs==inputs_) return false;
        // Never transfer a selection to a different source with the same name.
        // Deleted sources are deselected rather than silently re-enabled.
        for(auto it=choices_.begin();it!=choices_.end();) {
            if(std::none_of(inputs.begin(),inputs.end(),[&](const Input& i){return i.uuid==it->first;}))
                it=choices_.erase(it);
            else ++it;
        }
        inputs_=std::move(inputs);
        return true;
    }
    const std::vector<Input>& inputs() const { return inputs_; }
    Choice choice(const std::string& id) const {
        auto it=choices_.find(id);
        return it==choices_.end()?Choice{}:it->second;
    }
    bool set(const std::string& id, Choice c) {
        if(std::none_of(inputs_.begin(),inputs_.end(),[&](const Input& i){return i.uuid==id;})) return false;
        choices_[id]=c;
        return true;
    }
};
}
