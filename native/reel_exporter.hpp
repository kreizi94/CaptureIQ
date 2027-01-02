#pragma once
#include "../src/reel_plan.hpp"
#include <QProcess>
#include <QStandardPaths>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QSaveFile>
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
    struct Job {QString raw,folder;uint64_t endNs{};std::vector<uint64_t> marks;bool keepRaw{true};QString id;size_t nextClip{};};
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
    QString queuePath_;
    bool queueReady_{true};
    bool persist(){
        if(queuePath_.isEmpty())return true; // standalone test harness
        QJsonArray rows;
        auto add=[&](const Job& j){
            QJsonArray marks;for(auto t:j.marks)marks.append(QString::number(qulonglong(t)));
            rows.append(QJsonObject{{"raw",j.raw},{"folder",j.folder},{"end",QString::number(qulonglong(j.endNs))},{"marks",marks},{"keep",j.keepRaw},{"id",j.id},{"next",int(j.nextClip)}});
        };
        if(active_)add(*active_);for(const auto& j:queue_)add(j);
        QSaveFile file(queuePath_);const auto bytes=QJsonDocument(rows).toJson(QJsonDocument::Compact);
        return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit();
    }
    static QString binary(const QString& name){
        for(const auto& root:{QStringLiteral("/opt/homebrew/bin"),QStringLiteral("/usr/local/bin")}){
            auto path=QDir(root).filePath(name);if(QFileInfo(path).isExecutable())return path;
        }
        return QStandardPaths::findExecutable(name);
    }
    void finish(bool success,const QString& message){
        if(!temporary_.isEmpty())QFile::remove(temporary_);
        temporary_.clear();final_.clear();active_.reset();ranges_.clear();index_=0;result_.clear();status_=message;
        if(!persist()){queueReady_=false;status_+=QStringLiteral(" · Warteschlange konnte nicht gespeichert werden");}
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
            const bool legacy=raw.dir().dirName()==QStringLiteral("CaptureIQ Shorts")&&raw.fileName().startsWith(QStringLiteral("Replay"));
            const bool unified=raw.dir().canonicalPath()==QDir(active_->folder).canonicalPath()&&raw.fileName().startsWith(QStringLiteral("CaptureIQ-Replay-"));
            if(!active_->keepRaw&&raw.isFile()&&!raw.isSymLink()&&(legacy||unified))
                retained=!QFile::remove(active_->raw);
            finish(true,QStringLiteral("%1 Reel(s) exportiert%2").arg(ranges_.size()).arg(retained?QStringLiteral(" · Rohdatei behalten"):QString()));return;
        }
        const auto& range=ranges_[index_];const auto folder=QDir(active_->folder);
        if(!retry)software_=false;
        const auto stem=QStringLiteral("Highlight_%1_%2_%3").arg(QFileInfo(active_->raw).completeBaseName()).arg(index_+1).arg(active_->id);
        final_=folder.filePath(stem+QStringLiteral(".mp4"));temporary_=folder.filePath(stem+QStringLiteral(".partial.mp4"));
        // An existing final can be the result of a crash after atomic rename.
        if(QFileInfo::exists(final_)){verify_=true;probe_=false;temporary_.clear();startProcess(ffprobe_,{"-v","error","-show_entries","stream=codec_type:format=duration","-of","json",final_});return;}
        QFile::remove(temporary_);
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
        if(interrupted_){
            interrupted_=false;if(!temporary_.isEmpty())QFile::remove(temporary_);
            temporary_.clear();final_.clear();queue_.push_front(std::move(*active_));active_.reset();
            status_=QStringLiteral("Export pausiert · wartet auf freie OBS-Ausgabe");if(!persist())queueReady_=false;return;
        }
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
            ranges_=clipcore::planReels(active_->marks,active_->endNs,duration);index_=active_->nextClip;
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
        if(v!=1||a!=1||std::abs(actual-expected)>0.5||(!temporary_.isEmpty()&&(!QFileInfo(temporary_).isFile()||QFileInfo(temporary_).size()==0||!QFile::rename(temporary_,final_)))){
            finish(false,QStringLiteral("Reel konnte nicht gespeichert werden · Rohdatei behalten"));return;
        }
        temporary_.clear();final_.clear();++index_;active_->nextClip=index_;if(!persist()){queueReady_=false;status_=QStringLiteral("Warteschlange konnte nicht gespeichert werden · Rohdatei behalten");return;}startClip();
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
    void loadQueue(const QString& directory){
        queuePath_=QDir(directory).filePath("reel-queue.json");
        if(!QDir().mkpath(directory)){queueReady_=false;return;}
        QFile f(queuePath_);if(!f.exists())return;
        if(!f.open(QIODevice::ReadOnly)){queueReady_=false;return;}
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(f.readAll(),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isArray()){queueReady_=false;return;}
        for(const auto row:doc.array()){
            auto o=row.toObject();Job j;j.raw=o.value("raw").toString();j.folder=o.value("folder").toString();
            j.endNs=o.value("end").toString().toULongLong();j.keepRaw=o.value("keep").toBool(true);j.id=o.value("id").toString();
            j.nextClip=size_t(std::max(0,o.value("next").toInt()));
            for(const auto mark:o.value("marks").toArray())j.marks.push_back(mark.toString().toULongLong());
            if(!QFileInfo(j.raw).isAbsolute()||!QFileInfo(j.folder).isAbsolute()||!j.endNs||j.marks.empty()||QUuid(j.id).isNull()){queueReady_=false;queue_.clear();return;}
            queue_.push_back(std::move(j));
        }
    }
    bool canQueue()const{return queueReady_&&queue_.size()+(active_?1:0)<512;}
    bool enqueue(Job job){if(!canQueue())return false;job.id=QUuid::createUuid().toString(QUuid::WithoutBraces);queue_.push_back(std::move(job));if(!persist()){queue_.pop_back();queueReady_=false;return false;}status_=QStringLiteral("Export vorgemerkt · wartet auf freie OBS-Ausgabe");return true;}
    QString status()const{return status_;}
    QString errorDetails()const{return QString::fromUtf8(errorDetails_); }
    void pump(bool allowed){
        if(active_){if(!allowed&&process_.state()!=QProcess::NotRunning&&!interrupted_){interrupted_=true;process_.kill();}return;}
        if(!queueReady_||queue_.empty()||!allowed||process_.state()!=QProcess::NotRunning)return;
        active_=std::move(queue_.front());queue_.pop_front();
        if(!available()||!QFileInfo(active_->raw).isFile()||!QFileInfo(active_->folder).isDir()){
            finish(false,QStringLiteral("FFmpeg, Rohdatei oder Exportordner nicht verfügbar · Rohdatei behalten"));return;
        }
        probe_=true;status_=QStringLiteral("Prüfe Replay");startProcess(ffprobe_,{"-v","error","-show_entries","stream=codec_type,duration,bit_rate:format=duration","-of","json",active_->raw});
    }
};
}
