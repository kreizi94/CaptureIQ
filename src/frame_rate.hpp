#pragma once
#include <cstdint>
#include <limits>
#include <numeric>
namespace clipcore {
struct FrameRate {
    uint32_t num{},den{1};
    bool valid()const{return num&&den;}
};
inline FrameRate reduced(FrameRate f){
    if(!f.valid())return {};
    const auto gcd=std::gcd(f.num,f.den);
    return {f.num/gcd,f.den/gcd};
}
inline FrameRate divided(FrameRate rate,uint32_t divisor){
    if(!rate.valid()||!divisor)return {};
    const auto gcd=std::gcd(rate.num,divisor);
    const auto den=uint64_t(rate.den)*(divisor/gcd);
    if(den>std::numeric_limits<uint32_t>::max())return {};
    return reduced({rate.num/gcd,uint32_t(den)});
}
inline bool same_rate(FrameRate a,FrameRate b){
    return a.valid()&&b.valid()&&uint64_t(a.num)*b.den==uint64_t(b.num)*a.den;
}
// OBS renders all canvases on the global clock. An exact integer divisor
// avoids duplicate frames, uneven cadence and mislabeled encoder timebases.
inline uint32_t frame_divisor(FrameRate global,FrameRate requested){
    if(!global.valid()||!requested.valid())return 0;
    const auto num=uint64_t(global.num)*requested.den;
    const auto den=uint64_t(global.den)*requested.num;
    if(!den||num%den||num/den<1||num/den>std::numeric_limits<uint32_t>::max())return 0;
    return uint32_t(num/den);
}
}
