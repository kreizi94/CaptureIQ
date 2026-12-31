#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace clipcore {
using Ns = std::int64_t;
struct Range { Ns begin, end; }; // half-open, on one session clock
struct Source {
    std::string id, name, role;
    bool record{}, analyze{}, replay{};
};

// Metadata only. File retention and decode/keyframe alignment belong to the capture adapter.
class Session {
    std::map<std::string, Source> sources_;
    std::map<std::string, std::vector<Range>> coverage_;
public:
    void add_source(Source source) {
        if (source.id.empty() || source.name.empty()) throw std::invalid_argument("source identity");
        if (!sources_.emplace(source.id, source).second) throw std::invalid_argument("duplicate source");
    }
    const Source& source(const std::string& id) const { return sources_.at(id); }
    void rename(const std::string& id, const std::string& name) {
        if (name.empty()) throw std::invalid_argument("empty name");
        sources_.at(id).name = name;
    }
    void note_available(const std::string& id, Range r) {
        if (!sources_.at(id).replay || r.begin < 0 || r.end <= r.begin)
            throw std::invalid_argument("invalid replay coverage");
        auto& v = coverage_[id];
        v.push_back(r);
        std::sort(v.begin(), v.end(), [](Range a, Range b) { return a.begin < b.begin; });
        std::vector<Range> merged;
        for (auto x : v) {
            if (!merged.empty() && x.begin <= merged.back().end)
                merged.back().end = std::max(merged.back().end, x.end);
            else merged.push_back(x);
        }
        v = std::move(merged);
    }
    void evict_before(Ns boundary) {
        if (boundary < 0) throw std::invalid_argument("negative eviction");
        for (auto& [id, v] : coverage_) {
            v.erase(std::remove_if(v.begin(), v.end(), [boundary](Range r){ return r.end <= boundary; }), v.end());
            for (auto& r : v) r.begin = std::max(r.begin, boundary);
        }
    }
    // Never silently shorten or span a missing interval. Caller may explicitly request another range.
    bool can_export(Range desired) const {
        if (desired.begin < 0 || desired.end <= desired.begin) return false;
        bool any = false;
        for (const auto& [id, s] : sources_) {
            if (!s.replay) continue;
            any = true;
            auto it = coverage_.find(id);
            if (it == coverage_.end()) return false;
            if (std::none_of(it->second.begin(), it->second.end(), [desired](Range x) {
                return x.begin <= desired.begin && x.end >= desired.end;
            })) return false;
        }
        return any;
    }
};
}
