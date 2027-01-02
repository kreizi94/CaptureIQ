#pragma once
#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <QImage>
#include <QString>
#include <atomic>
#include <mutex>
#include <utility>
#include "../src/analysis_crop.hpp"
namespace captureiq {
// A separate, opt-in low-resolution crop of an ALREADY active source.
// No encoder, output, duplicate source, or showing/active reference counts.
// GPU work happens only when requested by the idle OCR worker.
class GameplaySampler {
    obs_source_t* source_{};
    bool registered_{};
    clipcore::AnalysisRegion region_{clipcore::AnalysisRegion::Left};
    std::atomic_bool profileProbe_{false};
    uint64_t interval_{1000000000ULL};
    std::atomic_bool inFlight_{false},requested_{false};
    std::atomic_uint64_t captureErrors_{0};
    gs_texrender_t* target_{};
    gs_stagesurf_t* stage_{};
    uint32_t stageW_{},stageH_{};
    uint64_t lastTick_{},lastSample_{},stageTime_{};
    unsigned pendingTicks_{};
    bool haveTick_{},haveSample_{},pending_{};
    std::mutex imageMutex_;
    QImage image_;
    uint64_t imageTime_{};
    void fail(){
        ++captureErrors_;pending_=false;requested_=false;inFlight_=false;
    }
    void render(){
        const auto now=obs_get_video_frame_time();
        if(haveTick_&&lastTick_==now)return;
        if(haveTick_&&now<lastTick_){haveSample_=false;if(pending_)fail();}
        haveTick_=true;lastTick_=now;
        if(pending_){
            if(++pendingTicks_<2)return;
            uint8_t* pixels=nullptr;uint32_t pitch=0;
            if(!gs_stagesurface_map(stage_,&pixels,&pitch)){fail();return;}
            QImage copy;
            if(pixels&&pitch>=stageW_*4){
                const QImage view(pixels,int(stageW_),int(stageH_),int(pitch),QImage::Format_RGB32);
                copy=view.copy();
            }
            gs_stagesurface_unmap(stage_);pending_=false;
            if(copy.isNull()){fail();return;}
            std::unique_lock<std::mutex> lock(imageMutex_,std::try_to_lock);
            if(!lock){fail();return;}
            image_=std::move(copy);imageTime_=stageTime_;
            return;
        }
        if(!requested_.load()||!source_||obs_source_removed(source_)||!obs_source_active(source_))return;
        if(haveSample_&&now>=lastSample_&&now-lastSample_<interval_)return;
        const auto c=clipcore::analysisCrop(obs_source_get_width(source_),obs_source_get_height(source_),profileProbe_.load()?clipcore::AnalysisRegion::Full:region_);
        if(!c.outW||!c.outH)return;
        requested_=false;lastSample_=now;haveSample_=true;
        if(!target_)target_=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
        if(stage_&&(stageW_!=c.outW||stageH_!=c.outH)){gs_stagesurface_destroy(stage_);stage_=nullptr;}
        if(!stage_){stage_=gs_stagesurface_create(c.outW,c.outH,GS_BGRA);stageW_=c.outW;stageH_=c.outH;}
        if(!target_||!stage_){fail();return;}
        gs_texrender_reset(target_);
        if(!gs_texrender_begin(target_,c.outW,c.outH)){fail();return;}
        const bool oldSrgb=gs_framebuffer_srgb_enabled();
        const bool oldLinear=gs_set_linear_srgb(false);
        gs_enable_framebuffer_srgb(false);
        gs_blend_state_push();gs_reset_blend_state();
        struct vec4 clear;vec4_set(&clear,0,0,0,1);
        gs_clear(GS_CLEAR_COLOR,&clear,1.0f,0);
        gs_ortho(float(c.x),float(c.x+c.w),float(c.y),float(c.y+c.h),-100.0f,100.0f);
        gs_matrix_identity();
        obs_source_video_render(source_);
        gs_blend_state_pop();
        gs_enable_framebuffer_srgb(oldSrgb);gs_set_linear_srgb(oldLinear);
        gs_texrender_end(target_);
        if(auto* texture=gs_texrender_get_texture(target_)){
            gs_stage_texture(stage_,texture);
            pending_=true;pendingTicks_=0;stageTime_=now;
        }else fail();
    }
    static void callback(void* data){static_cast<GameplaySampler*>(data)->render();}
public:
    ~GameplaySampler(){stop();}
    bool start(const QString& uuid,clipcore::AnalysisRegion region,int fps){
        stop();
        source_=obs_get_source_by_uuid(uuid.toUtf8().constData());
        if(!source_||!(obs_source_get_output_flags(source_)&OBS_SOURCE_VIDEO)){stop();return false;}
        region_=region;interval_=fps==2?500000000ULL:1000000000ULL;
        captureErrors_=0;registered_=true;obs_add_main_rendered_callback(callback,this);return true;
    }
    bool active()const{return source_&&!obs_source_removed(source_)&&obs_source_active(source_);}
    uint64_t errors()const{return captureErrors_.load();}
    bool request(bool probe=false){
        if(!registered_||!active())return false;
        bool expected=false;
        if(inFlight_.compare_exchange_strong(expected,true)){profileProbe_=probe;requested_=true;return true;}
        return false;
    }
    bool take(QImage& image,uint64_t& time,bool* probe=nullptr){
        std::unique_lock<std::mutex> lock(imageMutex_,std::try_to_lock);
        if(!lock||image_.isNull())return false;
        image=std::move(image_);image_=QImage();time=imageTime_;if(probe)*probe=profileProbe_.load();inFlight_=false;return true;
    }
    void stop(){
        if(registered_){obs_remove_main_rendered_callback(callback,this);registered_=false;}
        if(target_||stage_){
            obs_enter_graphics();
            if(stage_)gs_stagesurface_destroy(stage_);
            if(target_)gs_texrender_destroy(target_);
            obs_leave_graphics();
        }
        stage_=nullptr;target_=nullptr;stageW_=stageH_=0;
        if(source_){obs_source_release(source_);source_=nullptr;}
        pending_=haveTick_=haveSample_=false;
        requested_=false;inFlight_=false;
        std::lock_guard<std::mutex> lock(imageMutex_);image_=QImage();
    }
};
}
