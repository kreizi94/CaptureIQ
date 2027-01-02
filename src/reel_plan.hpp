#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
namespace clipcore {
struct ReelRange { double start{},end{}; uint64_t lastMarker{}; };
// Save after an eight-second tail, or batch every 30 seconds in continuous action.
// Drop expired markers rather than repeatedly requesting a replay they cannot be in.
inline std::vector<uint64_t> matureMarkers(std::vector<uint64_t> marks,uint64_t now){
    constexpr uint64_t sec=1000000000ULL;
    marks.erase(std::remove_if(marks.begin(),marks.end(),[&](uint64_t t){return t>now||now-t>75*sec;}),marks.end());
    if(marks.empty())return {};
    std::sort(marks.begin(),marks.end());
    if(now-marks.back()<8*sec&&now-marks.front()<30*sec)return {};
    marks.erase(std::remove_if(marks.begin(),marks.end(),[&](uint64_t t){return now-t<8*sec;}),marks.end());
    return marks;
}
// End time is the timestamp of the last video frame (+ frame duration).
// Work in file-relative seconds, using the measured video duration, never
// configured replay length or the time when the muxer finished writing.
inline std::vector<ReelRange> planReels(std::vector<uint64_t> marks,uint64_t videoEnd,double duration,double before=12,double after=8){
    std::vector<ReelRange> out;
    if(!videoEnd||!std::isfinite(duration)||duration<=0||before<0||after<0)return out;
    std::sort(marks.begin(),marks.end());marks.erase(std::unique(marks.begin(),marks.end()),marks.end());
    for(auto marker:marks){
        if(marker>videoEnd)continue;
        const double at=duration-double(videoEnd-marker)/1e9;
        if(at<0||at>duration)continue;
        double a=std::max(0.0,at-before);const double b=std::min(duration,at+after);
        if(b-a<1.0)continue;
        if(!out.empty()&&a<=out.back().end&&b-out.back().start<=60){
            out.back().end=std::max(out.back().end,b);out.back().lastMarker=marker;
        }else{
            if(!out.empty()&&a<out.back().end){
                // Marker is already in the previous reel: do not make a duplicate.
                if(at<=out.back().end){out.back().lastMarker=marker;continue;}
                a=out.back().end;
            }
            if(b-a>=1.0)out.push_back({a,b,marker});
        }
    }
    return out;
}
}
