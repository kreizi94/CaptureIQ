#pragma once
#include <cstdint>
namespace clipcore {
// Marker and decision are graphics-thread only. The texture must never be
// sampled from the marker itself: it is only compared with the current target.
enum class PreviewPath { Direct, Wait, Reuse };
class PreviewReuse {
    uint64_t frame_{};
    const void* target_{};
    bool marked_{};
public:
    void mark(uint64_t frame,const void* target){frame_=frame;target_=target;marked_=target!=nullptr;}
    PreviewPath choose(uint64_t frame,const void* target,bool compatible)const{
        if(!marked_||frame<frame_||frame-frame_>=250000000ULL)return PreviewPath::Direct;
        if(frame==frame_&&target&&target==target_)return compatible?PreviewPath::Reuse:PreviewPath::Direct;
        return PreviewPath::Wait;
    }
};
}
