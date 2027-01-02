#pragma once
#include "../src/reel_plan.hpp"
#include <QProcess>
#include <QStandardPaths>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUuid>
#include <deque>
#include <functional>
#include <optional>
namespace captureiq {
// Single asynchronous encoder process. No ffmpeg starts while OBS outputs run.
class ReelExporter : public QObject {
public:
    struct Job {QString raw,folder;uint64_t endNs{};std::vector<uint64_t> marks;bool keepRaw{true};};
private:
    QProcess process_;
    std::deque<Job> queue_;
    std::optional<Job> active_;
    std::vector<clipcore::ReelRange> ranges_;
    size_t index_{};
    int audios_{};
    int videoKbps_{20000};
    QString temporary_,final_,status_=QStringLiteral("Bereit"),ffmpeg_,ffprobe_;
    bool probe_{},verify_{},software_{},interrupted_{},stopping_{};
    QByteArray result_,errorDetails_;
    static QString binary(const QString& name){
        for(const auto& root:{QStringLiteral("/opt/homebrew/bin"),QStringLiteral("/usr/local/bin")}){
            auto path=QDir(root).filePath(name);if(QFileInfo(path).isExecutable())return path;
        }
        return QStandardPaths::findExecutable(name);
    }
    void finish(bool success,const QString& message){
        if(!temporary_.isEmpty())QFile::remove(temporary_);
        temporary_.clear();final_.clear();active_.reset();ranges_.clear();index_=0;result_.clear();status_=message;
        if(completed)completed(success);
    }
    void startProcess(const QString& program,const QStringList& args){
        result_.clear();errorDetails_.clear();process_.setProgram(program);process_.setArguments(args);process_.start();
    }
    void startClip(bool retry=false){
        if(!active_)return;
        if(index_>=ranges_.size()){
            // Delete only the exact, non-symlink private replay after ALL outputs
            // have been atomically published. Never touch the global OBS file.
            const auto raw=QFileInfo(active_->raw);
            bool retained=true;
            if(!active_->keepRaw&&raw.isFile()&&!raw.isSymLink()&&raw.dir().dirName()==QStringLiteral("CaptureIQ Shorts")&&raw.fileName().startsWith(QStringLiteral("Replay")))
                retained=!QFile::remove(active_->raw);
            finish(true,QStringLiteral("%1 Reel(s) exportiert%2").arg(ranges_.size()).arg(retained?QStringLiteral(" · Rohdatei behalten"):QString()));return;
        }
        const auto& range=ranges_[index_];const auto folder=QDir(active_->folder);
        if(!retry)software_=false;
        const auto stem=QStringLiteral("Highlight_%1_%2_%3").arg(QFileInfo(active_->raw).completeBaseName()).arg(index_+1).arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
        final_=folder.filePath(stem+QStringLiteral(".mp4"));temporary_=folder.filePath(stem+QStringLiteral(".partial.mp4"));
        QString filter;
        for(int i=0;i<audios_;++i)filter+=QStringLiteral("[0:a:%1]").arg(i);
        if(audios_>1)filter+=QStringLiteral("amix=inputs=%1:duration=longest:normalize=0,").arg(audios_);
        filter+=QStringLiteral("alimiter=limit=0.95:level=0:latency=1[a]");
        QStringList args{ "-hide_banner","-loglevel","error","-nostdin","-n","-threads","2","-ss",QString::number(range.start,'f',3),"-i",active_->raw,
            "-t",QString::number(range.end-range.start,'f',3),"-filter_complex_threads","1","-filter_complex",filter,
            "-map","0:v:0","-map","[a]"};
        if(software_)args<<"-c:v"<<"libx264"<<"-preset"<<"veryfast"<<"-crf"<<"18"<<"-threads"<<"2";
        else args<<"-c:v"<<"h264_videotoolbox"<<"-b:v"<<QString::number(videoKbps_)+"k";
        args<<"-c:a"<<"aac"<<"-b:a"<<"320k"<<"-movflags"<<"+faststart"<<temporary_;
        probe_=false;verify_=false;status_=QStringLiteral("Exportiere Reel %1/%2").arg(index_+1).arg(ranges_.size());startProcess(ffmpeg_,args);
    }
    void done(int code,QProcess::ExitStatus exit){
        if(stopping_||!active_)return;
        if(interrupted_){interrupted_=false;finish(false,QStringLiteral("Export wegen aktiver OBS-Ausgabe abgebrochen · Rohdatei behalten"));return;}
        if(code!=0||exit!=QProcess::NormalExit){
            if(!probe_&&!verify_&&!software_){QFile::remove(temporary_);software_=true;startClip(true);return;}
            finish(false,QStringLiteral("Export fehlgeschlagen · Rohdatei behalten"));return;
        }
        if(probe_){
            const auto json=QJsonDocument::fromJson(result_).object();double duration=0;audios_=0;videoKbps_=20000;
            for(const auto& value:json.value("streams").toArray()){
                auto stream=value.toObject();const auto type=stream.value("codec_type").toString();
                if(type=="video"&&duration==0){duration=stream.value("duration").toString().toDouble();
                    const double bitrate=stream.value("bit_rate").toString().toDouble();
                    if(bitrate>0)videoKbps_=int(std::clamp(bitrate*1.5/1000.0,20000.0,100000.0));
                }
                if(type=="audio")++audios_;
            }
            if(duration<=0)duration=json.value("format").toObject().value("duration").toString().toDouble();
            ranges_=clipcore::planReels(active_->marks,active_->endNs,duration);index_=0;
            // Some requested marks may have expired from the rolling replay.
            // Do not remove the original if any candidate could not be located.
            for(auto mark:active_->marks)if(clipcore::planReels({mark},active_->endNs,duration).empty())active_->keepRaw=true;
            if(ranges_.empty()||audios_<=0||audios_>6){finish(false,QStringLiteral("Keine gültigen Highlight-Bereiche oder Audiospuren · Rohdatei behalten"));return;}
            startClip();return;
        }
        if(!verify_){
            verify_=true;startProcess(ffprobe_,{"-v","error","-show_entries","stream=codec_type:format=duration","-of","json",temporary_});return;
        }
        const auto checked=QJsonDocument::fromJson(result_).object();int v=0,a=0;
        for(const auto& item:checked.value("streams").toArray()){
            auto type=item.toObject().value("codec_type").toString();if(type=="video")++v;else if(type=="audio")++a;
        }
        const double actual=checked.value("format").toObject().value("duration").toString().toDouble();
        const double expected=ranges_[index_].end-ranges_[index_].start;
        if(v!=1||a!=1||std::abs(actual-expected)>0.5||!QFileInfo(temporary_).isFile()||QFileInfo(temporary_).size()==0||!QFile::rename(temporary_,final_)){
            finish(false,QStringLiteral("Reel konnte nicht gespeichert werden · Rohdatei behalten"));return;
        }
        temporary_.clear();final_.clear();++index_;startClip();
    }
public:
    std::function<void(bool)> completed;
    explicit ReelExporter(QObject* parent=nullptr):QObject(parent){
        process_.setProcessChannelMode(QProcess::SeparateChannels);
        connect(&process_,&QProcess::readyReadStandardOutput,this,[this]{auto bytes=process_.readAllStandardOutput();if(result_.size()+bytes.size()<1024*1024)result_+=bytes;});
        connect(&process_,&QProcess::readyReadStandardError,this,[this]{errorDetails_+=process_.readAllStandardError();if(errorDetails_.size()>4096)errorDetails_=errorDetails_.right(4096);});
        connect(&process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int c,QProcess::ExitStatus e){result_+=process_.readAllStandardOutput();errorDetails_+=process_.readAllStandardError();if(errorDetails_.size()>4096)errorDetails_=errorDetails_.right(4096);done(c,e);});
        connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart&&active_&&!stopping_)finish(false,QStringLiteral("FFmpeg konnte nicht gestartet werden · Rohdatei behalten"));});
    }
    ~ReelExporter()override{stopping_=true;process_.disconnect(this);if(process_.state()!=QProcess::NotRunning){process_.kill();process_.waitForFinished(1500);}if(!temporary_.isEmpty())QFile::remove(temporary_);}
    bool available(){ffmpeg_=binary("ffmpeg");ffprobe_=binary("ffprobe");return !ffmpeg_.isEmpty()&&!ffprobe_.isEmpty();}
    bool busy()const{return active_.has_value()||!queue_.empty();}
    bool canQueue()const{return queue_.size()+(active_?1:0)<4;}
    bool enqueue(Job job){if(!canQueue())return false;queue_.push_back(std::move(job));status_=QStringLiteral("Export vorgemerkt · wartet auf freie OBS-Ausgabe");return true;}
    QString status()const{return status_;}
    QString errorDetails()const{return QString::fromUtf8(errorDetails_); }
    void pump(bool allowed){
        if(active_){if(!allowed&&process_.state()!=QProcess::NotRunning&&!interrupted_){interrupted_=true;process_.kill();}return;}
        if(queue_.empty()||!allowed||process_.state()!=QProcess::NotRunning)return;
        active_=std::move(queue_.front());queue_.pop_front();
        if(!available()||!QFileInfo(active_->raw).isFile()||!QFileInfo(active_->folder).isDir()){
            finish(false,QStringLiteral("FFmpeg, Rohdatei oder Exportordner nicht verfügbar · Rohdatei behalten"));return;
        }
        probe_=true;status_=QStringLiteral("Prüfe Replay");startProcess(ffprobe_,{"-v","error","-show_entries","stream=codec_type,duration,bit_rate:format=duration","-of","json",active_->raw});
    }
};
}
