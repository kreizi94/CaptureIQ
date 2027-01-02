#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace clipcore {
enum class AnalysisRegion { Full, Left, Right, Center, MultiplayerFeed };
struct AnalysisCrop {uint32_t x{},y{},w{},h{},outW{},outH{};};
inline AnalysisCrop analysisCrop(uint32_t w,uint32_t h,AnalysisRegion region){
    if(!w||!h)return {};
    AnalysisCrop c{0,0,w,h,0,0};
    if(region==AnalysisRegion::MultiplayerFeed){
        // COD MP Hardcore replay: feed occupies the left side around 60% height.
        c.w=std::max(1u,uint32_t(w*0.42));
        c.y=uint32_t(h*0.40);
        c.h=std::max(1u,uint32_t(h*0.26));
    }else if(region!=AnalysisRegion::Full){
        c.w=std::max(1u,uint32_t(double(w)*(region==AnalysisRegion::Center?0.50:0.45)));
        if(region==AnalysisRegion::Right)c.x=w-c.w;
        else if(region==AnalysisRegion::Center)c.x=(w-c.w)/2;
    }
    const double scale=std::min({1.0,960.0/c.w,720.0/c.h,std::sqrt(518400.0/(double(c.w)*c.h))});
    c.outW=std::max(1u,uint32_t(std::floor(c.w*scale)));
    c.outH=std::max(1u,uint32_t(std::floor(c.h*scale)));
    return c;
}
}
