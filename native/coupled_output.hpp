#pragma once
#include "video_canvas.hpp"
#include "../src/frame_rate.hpp"
#include "manual_profile.hpp"
#include <obs-frontend-api.h>
#include <QDir>
#include <QFileInfo>
#include <QUuid>
#include <vector>
#include <chrono>

namespace captureiq {
// A private video-only source, never listed as a user source or mixed into OBS audio.
// Its layout is the same normalized snapshot used by the preview.
struct PortraitComposition {
    std::mutex mutex;
    VideoCanvas::Snapshot snapshot;
    clipcore::CanvasSize size{};
    void replace(VideoCanvas::Snapshot next) {
        next.size=size;
        std::vector<VideoCanvas::Source> oldRefs,newRefs;
        auto visible=[](const auto& layers,auto& out){
            for(const auto& l:layers) if(l.visible &&
                std::find(out.begin(),out.end(),l.source)==out.end())out.push_back(l.source);
        };
        visible(next.layers,newRefs);
        {std::lock_guard<std::mutex> lock(mutex);visible(snapshot.layers,oldRefs);}
        for(auto& s:newRefs)if(std::find(oldRefs.begin(),oldRefs.end(),s)==oldRefs.end())obs_source_inc_showing(s.get());
        {std::lock_guard<std::mutex> lock(mutex);snapshot=std::move(next);}
        for(auto& s:oldRefs)if(std::find(newRefs.begin(),newRefs.end(),s)==newRefs.end())obs_source_dec_showing(s.get());
    }
    ~PortraitComposition(){replace({});}
    static void registerType() {
        static obs_source_info info{};
        info.id="captureiq_portrait_output";
        info.type=OBS_SOURCE_TYPE_INPUT;
        info.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_CUSTOM_DRAW|OBS_SOURCE_CAP_DISABLED|OBS_SOURCE_DO_NOT_DUPLICATE;
        info.get_name=[](void*)->const char*{return "CaptureIQ Shorts composition";};
        info.create=[](obs_data_t*,obs_source_t*)->void*{return new PortraitComposition;};
        info.destroy=[](void* data){delete static_cast<PortraitComposition*>(data);};
        info.get_width=[](void* data)->uint32_t{return static_cast<PortraitComposition*>(data)->size.width;};
        info.get_height=[](void* data)->uint32_t{return static_cast<PortraitComposition*>(data)->size.height;};
        info.video_render=[](void* data,gs_effect_t*){
            auto* self=static_cast<PortraitComposition*>(data);
            VideoCanvas::Snapshot snapshot;
            {std::lock_guard<std::mutex> lock(self->mutex);snapshot=self->snapshot;}
            VideoCanvas::drawSnapshot(snapshot,self->size.width,self->size.height);
            if(snapshot.previewReuse)snapshot.previewReuse->mark(obs_get_video_frame_time(),gs_get_render_target());
        };
        obs_register_source(&info);
    }
};

class CoupledOutput {
public:
    struct SavedReplay {QString path;uint64_t videoEndNs{};};
private:
    struct Slot {
        obs_output_t* output{};
        obs_output_t* global{};
        bool stopping{};
        uint32_t frameRateDivisor{1};
        QString manualVideoKey;
        QString error;
        std::atomic_int stopCode{0};
        std::atomic_bool stopped{false};
        std::atomic_bool saveRequested{false};
        bool savingConnected{},replayTracked{};
        std::atomic_uint64_t lastVideoEnd{0},savedEnd{0};
        std::atomic_bool writing{false};
        std::chrono::steady_clock::time_point writeStarted{};
        std::mutex savedMutex;
        std::vector<SavedReplay> saved;
        static void onPacket(obs_output_t*,encoder_packet* pkt,encoder_packet_time*,void* param){
            if(!pkt||pkt->type!=OBS_ENCODER_VIDEO||pkt->sys_dts_usec<=0||pkt->timebase_den<=0)return;
            auto* slot=static_cast<Slot*>(param);
            const int64_t delta=(pkt->pts-pkt->dts)*int64_t(pkt->timebase_num)*1000000LL/pkt->timebase_den;
            const int64_t end=pkt->sys_dts_usec+delta+int64_t(pkt->timebase_num)*1000000LL/pkt->timebase_den;
            if(end<=0)return;
            const auto time=uint64_t(end)*1000;
            auto old=slot->lastVideoEnd.load();
            while(time>old&&!slot->lastVideoEnd.compare_exchange_weak(old,time)){}
        }
        static void onOwnSaving(void* param,calldata_t*){
            auto* slot=static_cast<Slot*>(param);slot->savedEnd=slot->lastVideoEnd.load();
        }
        static void onOwnSaved(void* param,calldata_t*){
            auto* slot=static_cast<Slot*>(param);
            calldata_t data{};
            if(proc_handler_call(obs_output_get_proc_handler(slot->output),"get_last_replay",&data)){
                const auto* path=calldata_string(&data,"path");
                if(path&&*path){std::lock_guard<std::mutex> lock(slot->savedMutex);slot->saved.push_back({QString::fromUtf8(path),slot->savedEnd.load()});}
            }
            calldata_free(&data);slot->writing=false;
        }
        void trackReplay(){
            lastVideoEnd=0;savedEnd=0;writing=false;replayTracked=true;
            obs_output_add_packet_callback(output,onPacket,this);
            auto* handler=obs_output_get_signal_handler(output);
            signal_handler_connect(handler,"saving",onOwnSaving,this);
            signal_handler_connect(handler,"saved",onOwnSaved,this);
        }
        static void onSaving(void* param,calldata_t*){static_cast<Slot*>(param)->saveRequested=true;}
        static void onStop(void* param,calldata_t* data){
            auto* slot=static_cast<Slot*>(param);
            slot->stopCode=int(calldata_int(data,"code"));
            slot->stopped=true;
        }
        void release(){
            if(output){
                if(replayTracked){
                    obs_output_remove_packet_callback(output,onPacket,this);
                    auto* handler=obs_output_get_signal_handler(output);
                    signal_handler_disconnect(handler,"saving",onOwnSaving,this);
                    signal_handler_disconnect(handler,"saved",onOwnSaved,this);
                }
                signal_handler_disconnect(obs_output_get_signal_handler(output),"stop",onStop,this);
                obs_output_release(output);
            }
            if(global){
                if(savingConnected)signal_handler_disconnect(obs_output_get_signal_handler(global),"saving",onSaving,this);
                obs_output_release(global);
            }
            savingConnected=false;replayTracked=false;saveRequested=false;writing=false;lastVideoEnd=0;savedEnd=0;
            output=nullptr;global=nullptr;stopping=false;stopped=false;stopCode=0;frameRateDivisor=1;manualVideoKey.clear();
        }
    };
    Slot recording_,replay_;
    bool automaticReels_{};
    QString contentDirectory_;
    obs_canvas_t* canvas_{};
    obs_source_t* source_{};
    PortraitComposition* composition_{};
    clipcore::CanvasSize size_{};
    static QString str(const char* p){return QString::fromUtf8(p?p:"");}
    static void set(obs_data_t* data,const char* key,const QString& value){
        obs_data_set_string(data,key,value.toUtf8().constData());
    }
    static obs_data_t* duplicate(obs_data_t* original){
        auto* result=obs_data_create();
        if(original){obs_data_apply(result,original);obs_data_release(original);}
        return result;
    }
    void clearCanvas(){
        if(!canvas_)return;
        obs_canvas_set_channel(canvas_,0,nullptr);
        if(composition_)composition_->replace({});
        if(source_)obs_source_release(source_);
        obs_canvas_release(canvas_);
        canvas_=nullptr;source_=nullptr;composition_=nullptr;
    }
    bool ensureCanvas(VideoCanvas::Snapshot snapshot){
        if(canvas_)return true;
        if(std::none_of(snapshot.layers.begin(),snapshot.layers.end(),[](const auto& l){return l.visible;}))return false;
        obs_video_info video{};
        if(!obs_get_video_info(&video))return false;
        size_=snapshot.size;
        video.base_width=video.output_width=size_.width;
        video.base_height=video.output_height=size_.height;
        canvas_=obs_canvas_create_private("CaptureIQ Shorts",&video,EPHEMERAL);
        if(!canvas_||!obs_canvas_get_video(canvas_)){clearCanvas();return false;}
        source_=obs_source_create_private("captureiq_portrait_output","CaptureIQ Shorts composition",nullptr);
        if(!source_){clearCanvas();return false;}
        composition_=static_cast<PortraitComposition*>(obs_obj_get_data(source_));
        if(!composition_){clearCanvas();return false;}
        composition_->size=size_;
        composition_->replace(std::move(snapshot));
        obs_canvas_set_channel(canvas_,0,source_);
        blog(LOG_INFO,"[CaptureIQ Shorts] Portrait canvas %ux%u @ %u/%u",size_.width,size_.height,video.fps_num,video.fps_den);
        return true;
    }
    bool fail(Slot& slot,const QString& message){
        slot.error=message;
        blog(LOG_WARNING,"[CaptureIQ Shorts] %s",message.toUtf8().constData());
        slot.release();
        if(!recording_.output&&!replay_.output)clearCanvas();
        return false;
    }
    // All new private outputs use the selected content folder. Distinct,
    // UUID-prefixed names prevent collision with OBS or existing media.
    bool configurePath(obs_data_t* data,bool replay){
        if(contentDirectory_.isEmpty()||!QDir::isAbsolutePath(contentDirectory_)||!QDir().mkpath(contentDirectory_))return false;
        const auto target=QDir(contentDirectory_);
        set(data,"directory",target.absolutePath());
        const auto token=QUuid::createUuid().toString(QUuid::Id128);
        if(replay){
            set(data,"format",QStringLiteral("CaptureIQ-Replay-")+token+QStringLiteral("-%CCYY-%MM-%DD_%hh-%mm-%ss"));
        }else{
            const QFileInfo original(str(obs_data_get_string(data,"path")));
            if(original.fileName().isEmpty()||original.suffix().isEmpty())return false;
            const auto candidate=target.filePath(QStringLiteral("CaptureIQ-Recording-")+token+QStringLiteral("-")+original.fileName());
            if(QFileInfo::exists(candidate))return false;
            set(data,"path",candidate);
        }
        obs_data_set_bool(data,"allow_overwrite",false);
        return true;
    }
    bool start(Slot& slot,bool replay,VideoCanvas::Snapshot snapshot,clipcore::FrameRate requested){
        poll(slot);
        if(slot.output){slot.error="Vorherige Ausgabe wird noch beendet";return false;}
        slot.error.clear();
        slot.global=replay?obs_frontend_get_replay_buffer_output():obs_frontend_get_recording_output();
        if(!slot.global)return fail(slot,"OBS-Ausgabe nicht verfügbar");
        const auto id=str(obs_output_get_id(slot.global));
        if((replay&&id!="replay_buffer")||(!replay&&id!="ffmpeg_muxer"&&id!="mp4_output"&&id!="mov_output"))
            return fail(slot,"OBS-Aufnahmeformat nicht unterstützt: "+id);
        auto* globalVideo=obs_output_get_video_encoder(slot.global);
        if(!globalVideo)return fail(slot,"OBS-Videoencoder nicht verfügbar");
        if(!ensureCanvas(std::move(snapshot)))return fail(slot,"Keine aktive Videoquelle oder Hochformat-Leinwand nicht verfügbar");
        const auto* videoInfo=video_output_get_info(obs_canvas_get_video(canvas_));
        if(!videoInfo)return fail(slot,"OBS-Bildrate nicht verfügbar");
        const clipcore::FrameRate globalRate{videoInfo->fps_num,videoInfo->fps_den};
        const uint32_t divisor=requested.valid()?clipcore::frame_divisor(globalRate,requested):
            std::max(1u,obs_encoder_get_frame_rate_divisor(globalVideo));
        if(!divisor)return fail(slot,"Gewählte FPS passen nicht zum globalen OBS-Bildtakt. Bitte CaptureIQ-Einstellungen prüfen.");
        auto* settings=duplicate(obs_output_get_settings(slot.global));
        if(!configurePath(settings,replay)){obs_data_release(settings);return fail(slot,"Aufnahmeverzeichnis nicht verfügbar");}
        if(replay&&automaticReels_)obs_data_set_int(settings,"max_time_sec",90);
        auto* name=replay?"CaptureIQ Shorts Replay":"CaptureIQ Shorts Recording";
        slot.output=obs_output_create(id.toUtf8().constData(),name,settings,nullptr);
        obs_data_release(settings);
        if(!slot.output)return fail(slot,"CaptureIQ-Ausgabe konnte nicht erstellt werden");
        signal_handler_connect(obs_output_get_signal_handler(slot.output),"stop",Slot::onStop,&slot);
        // Clone the exact active OBS encoder settings rather than mutating the
        // main encoder, which must keep its horizontal video context.
        auto& other=replay?recording_:replay_;
        const bool sameVideo=other.output&&other.global&&!other.stopping&&
            !obs_output_paused(other.output)&&obs_output_get_video_encoder(other.global)==globalVideo&&
            obs_encoder_get_frame_rate_divisor(obs_output_get_video_encoder(other.output))==divisor;
        auto* vs=duplicate(obs_encoder_get_settings(globalVideo));
        const auto encoderName=QString(name)+" Video";
        auto* video=sameVideo?obs_encoder_get_ref(obs_output_get_video_encoder(other.output)):
            obs_video_encoder_create(obs_encoder_get_id(globalVideo),encoderName.toUtf8().constData(),vs,nullptr);
        obs_data_release(vs);
        if(!video)return fail(slot,"CaptureIQ-Videoencoder konnte nicht erstellt werden");
        if(!sameVideo){
            if(!obs_encoder_set_frame_rate_divisor(video,divisor)){
                obs_encoder_release(video);return fail(slot,"CaptureIQ-Bildrate konnte nicht eingestellt werden");
            }
            obs_encoder_set_video(video,obs_canvas_get_video(canvas_));
        }
        obs_output_set_video_encoder(slot.output,video);
        obs_encoder_release(video);
        for(size_t track=0;track<MAX_AUDIO_MIXES;++track){
            auto* globalAudio=obs_output_get_audio_encoder(slot.global,track);
            if(!globalAudio)continue;
            auto* as=duplicate(obs_encoder_get_settings(globalAudio));
            const auto audioName=QString(name)+QString(" Audio %1").arg(int(track+1));
            const bool sameAudio=sameVideo&&
                obs_output_get_audio_encoder(other.global,track)==globalAudio;
            auto* audio=sameAudio?obs_encoder_get_ref(obs_output_get_audio_encoder(other.output,track)):
                obs_audio_encoder_create(obs_encoder_get_id(globalAudio),audioName.toUtf8().constData(),as,
                                         obs_encoder_get_mixer_index(globalAudio),nullptr);
            obs_data_release(as);
            if(!audio)return fail(slot,"CaptureIQ-Audioencoder konnte nicht erstellt werden");
            if(!sameAudio)obs_encoder_set_audio(audio,obs_get_audio());
            obs_output_set_audio_encoder(slot.output,audio,track);
            obs_encoder_release(audio);
        }
        if(replay)slot.trackReplay();
        if(!obs_output_start(slot.output)){
            const auto error=str(obs_output_get_last_error(slot.output));
            return fail(slot,error.isEmpty()?QString("CaptureIQ-Ausgabe konnte nicht starten"):error);
        }
        if(replay){
            signal_handler_connect(obs_output_get_signal_handler(slot.global),"saving",Slot::onSaving,&slot);
            slot.savingConnected=true;
        }
        slot.frameRateDivisor=divisor;
        blog(LOG_INFO,"[CaptureIQ Shorts] %s started",name);
        return true;
    }
    bool startManual(Slot& slot,bool replay,VideoCanvas::Snapshot snapshot,clipcore::FrameRate requested){
        poll(slot);
        if(slot.output){slot.error="Vorherige Ausgabe wird noch beendet";return false;}
        slot.error.clear();
        // This path is intentionally independent from the horizontal OBS
        // output handler, so global recording/replay need not be active.
        ManualProfile profile;
        if(!profile.read(replay))return fail(slot,profile.error);
        if(!ensureCanvas(std::move(snapshot)))return fail(slot,"Keine aktive Videoquelle oder Hochformat-Leinwand nicht verfügbar");
        const auto* videoInfo=video_output_get_info(obs_canvas_get_video(canvas_));
        if(!videoInfo)return fail(slot,"OBS-Bildrate nicht verfügbar");
        const clipcore::FrameRate globalRate{videoInfo->fps_num,videoInfo->fps_den};
        const uint32_t divisor=requested.valid()?clipcore::frame_divisor(globalRate,requested):1;
        if(!divisor)return fail(slot,"Gewählte FPS passen nicht zum globalen OBS-Bildtakt.");
        if(!configurePath(profile.output.get(),replay))return fail(slot,"Aufnahmeverzeichnis nicht verfügbar");
        if(replay&&automaticReels_)obs_data_set_int(profile.output.get(),"max_time_sec",90);
        const auto* name=replay?"CaptureIQ Shorts Manual Replay":"CaptureIQ Shorts Manual Recording";
        slot.output=obs_output_create(profile.outputId.toUtf8().constData(),name,profile.output.get(),nullptr);
        if(!slot.output)return fail(slot,"Manuelle CaptureIQ-Ausgabe konnte nicht erstellt werden");
        signal_handler_connect(obs_output_get_signal_handler(slot.output),"stop",Slot::onStop,&slot);
        // Share the private video encoder across manual recording and replay
        // only if the profile settings and exact frame divisor agree.
        auto& other=replay?recording_:replay_;
        const QString key=profile.videoId+"|"+QString::number(divisor)+"|"+str(obs_data_get_json(profile.video.get()));
        const bool sameVideo=other.output&&!other.stopping&&!other.stopped.load()&&
            !obs_output_paused(other.output)&&other.manualVideoKey==key;
        auto* video=sameVideo?obs_encoder_get_ref(obs_output_get_video_encoder(other.output)):
            obs_video_encoder_create(profile.videoId.toUtf8().constData(),(QString(name)+" Video").toUtf8().constData(),profile.video.get(),nullptr);
        if(!video)return fail(slot,"Manueller Videoencoder nicht verfügbar");
        if(!sameVideo){
            if(!obs_encoder_set_frame_rate_divisor(video,divisor)){
                obs_encoder_release(video);return fail(slot,"Manuelle Bildrate konnte nicht eingestellt werden");
            }
            obs_encoder_set_video(video,obs_canvas_get_video(canvas_));
        }
        obs_output_set_video_encoder(slot.output,video);obs_encoder_release(video);
        size_t trackIndex=0;
        for(const auto& track:profile.tracks){
            auto* settings=obs_data_create();
            obs_data_set_int(settings,"bitrate",track.bitrate);
            auto* audio=obs_audio_encoder_create(profile.audioId.toUtf8().constData(),
                (QString(name)+" "+track.name).toUtf8().constData(),settings,track.mix,nullptr);
            obs_data_release(settings);
            if(!audio)return fail(slot,"Manueller Audioencoder für "+track.name+" nicht verfügbar");
            obs_encoder_set_audio(audio,obs_get_audio());
            obs_output_set_audio_encoder(slot.output,audio,trackIndex++);obs_encoder_release(audio);
        }
        if(replay)slot.trackReplay();
        if(!obs_output_start(slot.output)){
            const auto error=str(obs_output_get_last_error(slot.output));
            return fail(slot,error.isEmpty()?QString("Manuelle Ausgabe konnte nicht starten"):error);
        }
        slot.manualVideoKey=key;slot.frameRateDivisor=divisor;
        blog(LOG_INFO,"[CaptureIQ Shorts] %s started",name);
        return true;
    }
    static void stop(Slot& slot){
        if(slot.output&&!slot.stopping){slot.stopping=true;obs_output_stop(slot.output);}
    }
    void poll(Slot& slot){
        if(!slot.output||!slot.stopped.load())return;
        // OBS can stop the replay encoder while its final mux is still running.
        // Keep the output signal connection until the file is finalized.
        if(slot.replayTracked&&slot.writing.load()&&std::chrono::steady_clock::now()-slot.writeStarted<std::chrono::minutes(3))return;
        if(!slot.stopped.exchange(false))return;
        const int code=slot.stopCode.load();
        if(code!=0){
            slot.error=str(obs_output_get_last_error(slot.output));
            if(slot.error.isEmpty())slot.error=QString("Ausgabefehler (%1)").arg(code);
            blog(LOG_WARNING,"[CaptureIQ Shorts] %s",slot.error.toUtf8().constData());
        }
        slot.release();
    }
    static void shutdownSlot(Slot& slot){
        if(slot.output){
            if(obs_output_active(slot.output))obs_output_force_stop(slot.output);
            slot.release(); // OBS joins its output/muxer teardown before returning.
        }
    }
public:
    ~CoupledOutput(){shutdown();}
    void startRecording(VideoCanvas::Snapshot s,clipcore::FrameRate fps={}){start(recording_,false,std::move(s),fps);}
    void startReplay(VideoCanvas::Snapshot s,clipcore::FrameRate fps={}){start(replay_,true,std::move(s),fps);}
    bool startManualRecording(VideoCanvas::Snapshot s,clipcore::FrameRate fps={}){return startManual(recording_,false,std::move(s),fps);}
    bool startManualReplay(VideoCanvas::Snapshot s,clipcore::FrameRate fps={}){return startManual(replay_,true,std::move(s),fps);}
    bool recordingStopping()const{return recording_.stopping;}
    bool replayStopping()const{return replay_.stopping;}
    QString recordingError()const{return recording_.error;}
    QString replayError()const{return replay_.error;}
    void stopRecording(){stop(recording_);}
    void stopReplay(){stop(replay_);}
    void pauseRecording(bool pause){
        if(recording_.output&&obs_output_can_pause(recording_.output)){
            if(replay_.output&&obs_output_get_video_encoder(recording_.output)==obs_output_get_video_encoder(replay_.output)){
                blog(LOG_WARNING,"[CaptureIQ Shorts] Cannot pause shared recording/replay encoder");return;
            }
            obs_output_pause(recording_.output,pause);
        }
    }
    bool takeSaveRequest(){return replay_.saveRequested.exchange(false);}
    std::vector<SavedReplay> takeSavedReplays(){
        std::lock_guard<std::mutex> lock(replay_.savedMutex);std::vector<SavedReplay> out;out.swap(replay_.saved);return out;
    }
    void setAutomaticReels(bool value){automaticReels_=value;}
    void setContentDirectory(const QString& path){contentDirectory_=path;}
    uint64_t replayClock()const{return replay_.lastVideoEnd.load();}
    bool replayWriting()const{return replay_.writing.load();}
    bool saveReplay(){
        if(!replay_.output||replay_.stopping||!obs_output_active(replay_.output))return false;
        if(replay_.writing.exchange(true))return false;
        replay_.writeStarted=std::chrono::steady_clock::now();
        calldata_t data{};
        if(!proc_handler_call(obs_output_get_proc_handler(replay_.output),"save",&data)){
            replay_.error="Replay konnte nicht gespeichert werden";
            blog(LOG_WARNING,"[CaptureIQ Shorts] Replay save procedure unavailable");
            replay_.writing=false;calldata_free(&data);return false;
        }
        calldata_free(&data);return true;
    }
    void tick(VideoCanvas::Snapshot snapshot){
        poll(recording_);poll(replay_);
        if(!recording_.output&&!replay_.output){clearCanvas();return;}
        if(composition_)composition_->replace(std::move(snapshot));
    }
    uint32_t displayFrameRateDivisor()const{
        return recording_.output?recording_.frameRateDivisor:replay_.output?replay_.frameRateDivisor:1;
    }
    bool busy() const{return recording_.output||replay_.output;}
    bool recording() const{return recording_.output!=nullptr;}
    bool replaying() const{return replay_.output!=nullptr;}
    QString status(bool recordingDisabled=false,bool replayDisabled=false) const {
        auto label=[](const Slot& s)->QString{
            if(!s.error.isEmpty())return "Fehler: "+s.error;
            if(s.stopping)return "Wird beendet";
            if(s.output&&obs_output_paused(s.output))return "Pausiert";
            return s.output?"Aktiv":"Inaktiv";
        };
        return "Aufnahme: "+(recordingDisabled?QString("Deaktiviert"):label(recording_))+" · Replay: "+(replayDisabled?QString("Deaktiviert"):label(replay_));
    }
    void shutdown(){shutdownSlot(recording_);shutdownSlot(replay_);clearCanvas();}
};
}
