#pragma once
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <util/platform.h>
#include <util/bmem.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QString>
#include <memory>
#include <cstdlib>
#include <vector>

namespace captureiq {
// Build a private recording configuration from the active OBS profile, without
// starting, mutating or borrowing an uninitialized frontend recording output.
class ManualProfile {
    struct DataRelease {void operator()(obs_data_t* value)const{if(value)obs_data_release(value);}};
    using Data=std::unique_ptr<obs_data_t,DataRelease>;
    static QString str(const char* s){return QString::fromUtf8(s?s:"");}
    static void set(obs_data_t* data,const char* key,const QString& value){obs_data_set_string(data,key,value.toUtf8().constData());}
    static bool encoderAvailable(const QString& id){
        const char* current=nullptr;
        for(size_t i=0;obs_enum_encoder_types(i,&current);++i)if(str(current)==id)return true;
        return false;
    }
    static int audioBitrate(const QString& id,int preferred){
        // OBS audio encoders may expose only discrete bitrates. Use the closest
        // supported value, rather than silently switching encoders or tracks.
        auto* props=obs_get_encoder_properties(id.toUtf8().constData());
        if(!props)return preferred;
        auto* p=obs_properties_get(props,"bitrate");
        int result=preferred;
        if(p&&obs_property_get_type(p)==OBS_PROPERTY_LIST&&obs_property_list_format(p)==OBS_COMBO_FORMAT_INT){
            int best=0;
            for(size_t i=0;i<obs_property_list_item_count(p);++i){
                const auto n=obs_property_list_item_int(p,i);
                if(n>0&&n<=10000&&(!best||std::abs(int(n)-preferred)<std::abs(best-preferred)))best=int(n);
            }
            if(best)result=best;
        }
        obs_properties_destroy(props);return result;
    }
public:
    struct Track {int mix{};int bitrate{};QString name;};
    QString outputId,videoId,audioId;
    Data video{nullptr},output{nullptr};
    std::vector<Track> tracks;
    QString error;
    bool read(bool replay){
        auto* config=obs_frontend_get_profile_config();
        if(!config){error="OBS-Profil nicht verfügbar";return false;}
        const auto get=[&](const char* section,const char* key){return str(config_get_string(config,section,key));};
        const auto integer=[&](const char* section,const char* key){return config_get_int(config,section,key);};
        const auto flag=[&](const char* section,const char* key){return config_get_bool(config,section,key);};
        if(get("Output","Mode").compare("Advanced",Qt::CaseInsensitive)!=0){
            error="Unabhängige manuelle Ausgabe benötigt derzeit den erweiterten OBS-Ausgabemodus. Automatisch funktioniert weiterhin auch im einfachen Modus.";return false;
        }
        if(get("AdvOut","RecType").compare("Standard",Qt::CaseInsensitive)!=0){
            error="Manuelle Ausgabe unterstützt derzeit Standard-Aufnahmen, nicht benutzerdefinierte FFmpeg-Ausgaben.";return false;
        }
        // Stream-encoder presets may be modified by a streaming service. Do
        // not pretend the unadjusted profile JSON is an exact recording clone.
        videoId=get("AdvOut","RecEncoder");
        if(videoId.compare("none",Qt::CaseInsensitive)==0){
            error="Bitte einen eigenen Aufnahmeencoder in OBS wählen (statt Stream-Encoder verwenden).";return false;
        }
        if(videoId=="vt_h264_hw")videoId="com.apple.videotoolbox.videoencoder.h264.gva";
        if(videoId=="vt_h264_sw")videoId="com.apple.videotoolbox.videoencoder.h264";
        audioId=get("AdvOut","RecAudioEncoder");
        if(audioId.compare("none",Qt::CaseInsensitive)==0)audioId=get("AdvOut","AudioEncoder");
        if(!encoderAvailable(videoId)||!encoderAvailable(audioId)){
            error="Der konfigurierte OBS-Video- oder Audioencoder ist nicht verfügbar.";return false;
        }
        char* profile=obs_frontend_get_current_profile_path();
        const auto directory=str(profile);if(profile)bfree(profile);
        if(directory.isEmpty()){error="OBS-Profilordner fehlt";return false;}
        const auto encoderPath=QDir(directory).filePath("recordEncoder.json");
        if(QFileInfo::exists(encoderPath)){
            QFile file(encoderPath);
            if(!file.open(QIODevice::ReadOnly)){error="Aufnahmeencoder-Einstellungen nicht lesbar";return false;}
            const auto json=file.readAll();
            video.reset(obs_data_create_from_json(json.constData()));
            if(!video){error="Aufnahmeencoder-Einstellungen ungültig";return false;}
        }else video.reset(obs_data_create());
        const auto format=get("AdvOut","RecFormat2");
        QString extension;
        if(format=="hybrid_mov"||format=="fragmented_mov"||format=="mov")extension="mov";
        else if(format=="hybrid_mp4"||format=="fragmented_mp4"||format=="mp4")extension="mp4";
        else if(format=="mkv")extension="mkv";
        else if(format=="flv")extension="flv";
        else if(format=="ts")extension="ts";
        else{error="Manuelles Aufnahmeformat nicht unterstützt: "+format;return false;}
        outputId=replay?"replay_buffer":format=="hybrid_mov"?"mov_output":format=="hybrid_mp4"?"mp4_output":"ffmpeg_muxer";
        const auto path=get("AdvOut","RecFilePath");
        if(path.isEmpty()||!QFileInfo(path).isDir()){error="OBS-Aufnahmeverzeichnis nicht verfügbar";return false;}
        auto filenameFormat=get("Output","FilenameFormatting");
        if(filenameFormat.isEmpty())filenameFormat="%CCYY-%MM-%DD %hh-%mm-%ss";
        const bool spaces=!flag("AdvOut","RecFileNameWithoutSpace");
        auto muxer=get("AdvOut","RecMuxerCustom");
        if(format.startsWith("fragmented")&&!muxer.contains("movflags"))
            muxer=QString("movflags=frag_keyframe+empty_moov+delay_moov ")+muxer;
        output.reset(obs_data_create());
        set(output.get(),"directory",path);
        set(output.get(),"extension",extension);
        set(output.get(),"muxer_settings",muxer);
        obs_data_set_bool(output.get(),"allow_spaces",spaces);
        obs_data_set_bool(output.get(),"allow_overwrite",false);
        if(replay){
            auto prefix=get("SimpleOutput","RecRBPrefix");
            auto suffix=get("SimpleOutput","RecRBSuffix");
            if(!prefix.isEmpty())filenameFormat=prefix+" "+filenameFormat;
            if(!suffix.isEmpty())filenameFormat+=" "+suffix;
            const auto seconds=integer("AdvOut","RecRBTime");
            const auto mb=integer("AdvOut","RecRBSize");
            if(seconds<=0||mb<0){error="Bitte Replay-Dauer und Speicherlimit in OBS einstellen.";return false;}
            set(output.get(),"format",filenameFormat);
            obs_data_set_int(output.get(),"max_time_sec",seconds);
            const auto rate=str(obs_data_get_string(video.get(),"rate_control")).toUpper();
            obs_data_set_int(output.get(),"max_size_mb",(rate=="CBR"||rate=="VBR"||rate=="ABR")?0:mb);
        }else{
            char* generated=os_generate_formatted_filename(extension.toUtf8().constData(),spaces,filenameFormat.toUtf8().constData());
            auto filename=QFileInfo(str(generated)).fileName();if(generated)bfree(generated);
            if(filename.isEmpty())filename=QDateTime::currentDateTime().toString("yyyy-MM-dd hh-mm-ss")+"."+extension;
            set(output.get(),"path",QDir(path).filePath(filename));
            set(output.get(),"format",filenameFormat);
            if(flag("AdvOut","RecSplitFile")){
                obs_data_set_bool(output.get(),"split_file",true);
                const auto type=get("AdvOut","RecSplitFileType");
                obs_data_set_int(output.get(),"max_time_sec",type.compare("Time",Qt::CaseInsensitive)==0?integer("AdvOut","RecSplitFileTime")*60:0);
                obs_data_set_int(output.get(),"max_size_mb",type.compare("Size",Qt::CaseInsensitive)==0?integer("AdvOut","RecSplitFileSize"):0);
            }
        }
        int mask=int(integer("AdvOut","RecTracks"));
        if(format=="flv"){
            const int track=int(integer("AdvOut","FLVTrack"));
            mask=track>=1&&track<=MAX_AUDIO_MIXES?1<<(track-1):0;
        }
        if(!mask){const int track=int(integer("AdvOut","TrackIndex"));mask=track>=1&&track<=MAX_AUDIO_MIXES?1<<(track-1):0;}
        for(int i=0;i<MAX_AUDIO_MIXES;++i)if(mask&(1<<i)){
            const auto key=QString("Track%1Bitrate").arg(i+1);
            const auto nameKey=QString("Track%1Name").arg(i+1);
            auto bitrate=int(integer("AdvOut",key.toUtf8().constData()));if(bitrate<=0)bitrate=160;
            auto name=get("AdvOut",nameKey.toUtf8().constData());
            if(name.isEmpty())name=QString("Track%1").arg(i+1);
            tracks.push_back({i,audioBitrate(audioId,bitrate),name});
        }
        if(tracks.empty()){error="Keine OBS-Aufnahmespuren konfiguriert";return false;}
        return true;
    }
};
}
