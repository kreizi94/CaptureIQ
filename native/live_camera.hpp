#pragma once
#include "coupled_output.hpp"
#include "mac_camera_sink.hpp"
#include <cstring>


namespace captureiq {
class LiveCamera {
    static constexpr const char* outputId="captureiq_virtual_camera_output";
    obs_canvas_t* canvas_{};
    obs_source_t* source_{};
    PortraitComposition* composition_{};
    obs_output_t* output_{};
    std::atomic_bool stopped_{false};
    bool stopping_{};
    QString error_;
    static void onStop(void* param,calldata_t*){
        static_cast<LiveCamera*>(param)->stopped_=true;
    }
    static bool competingCamera(){
        if(obs_frontend_virtualcam_active())return true;
        bool found=false;
        obs_enum_outputs([](void* context,obs_output_t* out){
            const auto* id=obs_output_get_id(out);
            if(!id||!obs_output_active(out)||std::strcmp(id,outputId)==0)return true;
            const auto value=QString::fromUtf8(id).toLower();
            if(value.contains("virtualcam")||value.contains("virtual_camera")||value.contains("virtual_cam")){
                *static_cast<bool*>(context)=true;return false;
            }
            return true;
        },&found);
        return found;
    }
    void release(){
        if(output_){
            signal_handler_disconnect(obs_output_get_signal_handler(output_),"stop",onStop,this);
            obs_output_release(output_);output_=nullptr;
        }
        if(canvas_)obs_canvas_set_channel(canvas_,0,nullptr);
        if(composition_)composition_->replace({});
        if(source_)obs_source_release(source_);
        if(canvas_)obs_canvas_release(canvas_);
        canvas_=nullptr;source_=nullptr;composition_=nullptr;
        stopping_=false;stopped_=false;
    }
    bool fail(QString reason){
        error_=std::move(reason);
        blog(LOG_WARNING,"[CaptureIQ Live] %s",error_.toUtf8().constData());
        release();return false;
    }
#ifdef __APPLE__
    struct RawOutput {
        obs_output_t* output;
        MacCameraSink sink;
        uint32_t divisor{1};
        uint32_t frameIndex{};
    };
#endif
public:
    static void registerType(){
#ifdef __APPLE__
        static obs_output_info info{};
        info.id=outputId;info.flags=OBS_OUTPUT_VIDEO;
        info.get_name=[](void*)->const char*{return "CaptureIQ Live Camera";};
        info.create=[](obs_data_t* settings,obs_output_t* out)->void*{
            auto* self=new RawOutput{out};
            const auto value=obs_data_get_int(settings,"frame_divisor");
            self->divisor=value>=1&&value<=UINT32_MAX?uint32_t(value):1;
            return self;
        };
        info.destroy=[](void* data){delete static_cast<RawOutput*>(data);};
        info.start=[](void* data)->bool{
            auto* self=static_cast<RawOutput*>(data);auto* out=self->output;
            if(!obs_output_can_begin_data_capture(out,0))return false;
            const auto* video=video_output_get_info(obs_output_video(out));
            if(!video)return false;
            video_scale_info conversion{};
            conversion.format=VIDEO_FORMAT_NV12;
            conversion.width=video->width;conversion.height=video->height;
            conversion.colorspace=VIDEO_CS_709;conversion.range=VIDEO_RANGE_PARTIAL;
            obs_output_set_video_conversion(out,&conversion);
            std::string error;
            const auto rate=clipcore::divided({video->fps_num,video->fps_den},self->divisor);
            self->frameIndex=0;
            if(!rate.valid()||!self->sink.start(video->width,video->height,rate.num,rate.den,error)){
                obs_output_set_last_error(out,error.c_str());return false;
            }
            if(!obs_output_begin_data_capture(out,0)){self->sink.stop();return false;}
            return true;
        };
        info.stop=[](void* data,uint64_t){
            auto* self=static_cast<RawOutput*>(data);
            self->sink.stop();obs_output_end_data_capture(self->output);
        };
        info.raw_video=[](void* data,video_data* frame){
            auto* self=static_cast<RawOutput*>(data);
            const bool send=self->frameIndex==0;
            if(++self->frameIndex>=self->divisor)self->frameIndex=0;
            if(!send)return;
            self->sink.frame(frame->data[0],frame->data[1],
                frame->linesize[0],frame->linesize[1],frame->timestamp);
        };
        obs_register_output(&info);
#endif
    }
    ~LiveCamera(){shutdown();}
    bool busy()const{return output_!=nullptr;}
    bool stopping()const{return stopping_;}
    bool active()const{return output_&&!stopping_&&obs_output_active(output_);}
    QString error()const{return error_;}
    QString status()const{
        if(stopping_)return QStringLiteral("Wird beendet");
        if(active())return QStringLiteral("Aktiv");
        if(!error_.isEmpty())return QStringLiteral("Fehler: ")+error_;
        return QStringLiteral("Inaktiv");
    }
    bool start(VideoCanvas::SnapshotPtr snapshot,clipcore::FrameRate requested={}){
        if(busy())return false;
        error_.clear();
#ifndef __APPLE__
        return fail(QStringLiteral("Virtuelle Kamera auf dieser Plattform nicht unterstützt"));
#else
        if(competingCamera())return fail(QStringLiteral("Bitte zuerst die virtuelle Kamera von OBS bzw. Aitum beenden."));
        if(!snapshot||std::none_of(snapshot->layers.begin(),snapshot->layers.end(),[](const auto& layer){return layer.visible;}))
            return fail(QStringLiteral("Bitte zuerst eine sichtbare Videoquelle unter Live hinzufügen."));
        obs_video_info video{};
        if(!obs_get_video_info(&video))return fail(QStringLiteral("OBS-Video nicht verfügbar"));
        const clipcore::FrameRate globalRate{video.fps_num,video.fps_den};
        const uint32_t divisor=requested.valid()?clipcore::frame_divisor(globalRate,requested):1;
        if(!divisor)return fail(QStringLiteral("Gewählte FPS passen nicht zum globalen OBS-Bildtakt. Bitte CaptureIQ-Einstellungen prüfen."));
        video.base_width=video.output_width=snapshot->size.width;
        video.base_height=video.output_height=snapshot->size.height;
        video.output_format=VIDEO_FORMAT_NV12;
        video.colorspace=VIDEO_CS_709;video.range=VIDEO_RANGE_PARTIAL;video.gpu_conversion=true;
        canvas_=obs_canvas_create_private("CaptureIQ Live",&video,EPHEMERAL);
        if(!canvas_||!obs_canvas_get_video(canvas_))return fail(QStringLiteral("Live-Leinwand konnte nicht erstellt werden"));
        source_=obs_source_create_private("captureiq_portrait_output","CaptureIQ Live composition",nullptr);
        if(!source_)return fail(QStringLiteral("Live-Komposition konnte nicht erstellt werden"));
        composition_=static_cast<PortraitComposition*>(obs_obj_get_data(source_));
        if(!composition_)return fail(QStringLiteral("Live-Komposition nicht verfügbar"));
        composition_->size=snapshot->size;
        composition_->replace(std::move(snapshot));obs_canvas_set_channel(canvas_,0,source_);
        auto* settings=obs_data_create();
        obs_data_set_int(settings,"frame_divisor",divisor);
        output_=obs_output_create(outputId,"CaptureIQ Live Camera",settings,nullptr);
        obs_data_release(settings);
        if(!output_)return fail(QStringLiteral("Kamera-Ausgabe konnte nicht erstellt werden"));
        signal_handler_connect(obs_output_get_signal_handler(output_),"stop",onStop,this);
        obs_output_set_media(output_,obs_canvas_get_video(canvas_),obs_get_audio());
        if(!obs_output_start(output_)){
            const auto* reason=obs_output_get_last_error(output_);
            return fail(reason&&*reason?QString::fromUtf8(reason):QStringLiteral("Virtuelle Kamera konnte nicht starten"));
        }
        const auto rate=clipcore::divided(globalRate,divisor);
        blog(LOG_INFO,"[CaptureIQ Live] Camera started %ux%u @ %u/%u",video.output_width,video.output_height,rate.num,rate.den);
        return true;
#endif
    }
    void stop(){
        if(output_&&!stopping_){stopping_=true;obs_output_stop(output_);}
    }
    void tick(VideoCanvas::SnapshotPtr snapshot){
        if(stopped_.exchange(false)){release();return;}
        if(active()){
            if(competingCamera()){
                error_=QStringLiteral("Andere virtuelle Kamera wurde gestartet");stop();return;
            }
            composition_->replace(std::move(snapshot));
        }
    }
    void shutdown(){
        if(output_&&obs_output_active(output_))obs_output_force_stop(output_);
        release();error_.clear();
    }
};
}
