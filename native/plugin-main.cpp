#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTabBar>
#include <QLineEdit>
#include <QAbstractItemModel>
#include "source_list.hpp"
#include <QListWidget>
#include <QStackedWidget>
#include "video_canvas.hpp"
#include "coupled_output.hpp"
#include "live_camera.hpp"
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QPointer>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QHideEvent>
#include <QResizeEvent>
#include <QSizePolicy>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QDesktopServices>
#include <QUrl>
#include <QDockWidget>
#include "update_http.hpp"
#include <future>
#include <chrono>
#include <atomic>
#include <QRegularExpression>
#include <QMenu>
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QToolButton>
#include <QToolBar>
#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QTabWidget>
#include <QGroupBox>
#include <QStyle>
#include <QFontMetrics>
#include <QEvent>
#include <util/config-file.h>
#include <QMessageBox>
#include <QFileDialog>
#include <QScrollArea>
#include <util/bmem.h>
#include "export_settings.hpp"
#include "highlight_worker.hpp"
#include "reel_exporter.hpp"
#include "gameplay_sampler.hpp"
#include "game_settings.hpp"
#include <QStringList>
#ifndef CAPTUREIQ_BUILD
#define CAPTUREIQ_BUILD 0
#endif
#ifndef CAPTUREIQ_BUILD_ATTEMPT
#define CAPTUREIQ_BUILD_ATTEMPT 0
#endif
#ifndef CAPTUREIQ_VERSION
#define CAPTUREIQ_VERSION "0.13.6-dev"
#endif
#include "../src/source_selection.hpp"
#include "../src/output_mode.hpp"

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_description(void) {
    return "CaptureIQ Shorts portrait recording and replay companion";
}

namespace {
constexpr const char* dockId = "org.obs-clip-core.sources";
bool curlReady=false;
std::string copy(const char* p) { return p ? p : ""; }

bool collect(void* context, obs_source_t* source) {
    auto& inputs = *static_cast<std::vector<clipcore::Input>*>(context);
    const auto flags = obs_source_get_output_flags(source);
    inputs.push_back({copy(obs_source_get_uuid(source)), copy(obs_source_get_name(source)),
                      obs_source_is_group(source)?"group":copy(obs_source_get_id(source)), bool(flags & OBS_SOURCE_AUDIO),
                      bool(flags & OBS_SOURCE_VIDEO)});
    return true;
}

// Keep the preview widget portrait, not a wide display with black bars.
class PortraitHost final : public QWidget {
    QStackedWidget* stack_;
protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        const auto v=clipcore::viewport(width(),height());
        stack_->setGeometry(int(std::lround(v.x)),int(std::lround(v.y)),
                            int(std::lround(v.w)),int(std::lround(v.h)));
    }
public:
    explicit PortraitHost(QWidget* parent):QWidget(parent),stack_(new QStackedWidget(this)) {
        setMinimumHeight(200);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        stack_->setMinimumSize(1,1);
    }
    QStackedWidget* stack() const { return stack_; }
};
// A single-line readout must never increase the dock minimum width or
// break a unit onto its own line. Very narrow docks elide at the end.
class CompactFormatLabel final : public QLabel {
    QString fullText_;
    void refreshText(){
        const int room=std::max(0,contentsRect().width());
        QLabel::setText(fontMetrics().elidedText(fullText_,Qt::ElideRight,room));
    }
protected:
    void resizeEvent(QResizeEvent* event)override{
        QLabel::resizeEvent(event);refreshText();
    }
    void changeEvent(QEvent* event)override{
        QLabel::changeEvent(event);
        if(event->type()==QEvent::FontChange||event->type()==QEvent::StyleChange)refreshText();
    }
public:
    explicit CompactFormatLabel(QWidget* parent):QLabel(parent){
        setWordWrap(false);setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        setTextFormat(Qt::PlainText);
    }
    void setCompactText(const QString& text,const QString& details){
        fullText_=text;
        setAccessibleName(fullText_);
        setToolTip(details);refreshText();
    }
};
class ShortsDock final : public QWidget {
    static constexpr int Shorts=0,Live=1;
    int active_=Shorts;
    QString exportConfigPath_;
    captureiq::ExportSettings exportSettings_;
    void openContentDirectory(const QString& path,bool createDefault=false){
        if(path.isEmpty()||!QDir::isAbsolutePath(path)){
            QMessageBox::information(this,tr("Content-Ordner"),tr("Es ist noch kein gültiger Ordner eingestellt."));return;
        }
        if(createDefault&&!QFileInfo(path).isDir()&&path==captureiq::defaultExportDirectory())QDir().mkpath(path);
        if(!QFileInfo(path).isDir()){
            QMessageBox::warning(this,tr("Content-Ordner"),tr("Ordner nicht verfügbar:\n%1").arg(path));return;
        }
        if(!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            QMessageBox::warning(this,tr("Content-Ordner"),tr("Ordner konnte nicht geöffnet werden:\n%1").arg(path));
    }
    void loadExportSettings(){
        char* path=obs_module_config_path("export-settings.json");
        if(!path)return;
        exportConfigPath_=QString::fromUtf8(path);
        bfree(path);
        exportSettings_=captureiq::loadExportSettings(exportConfigPath_);
    }
    std::array<clipcore::SourceSelection,2> selections_;
    std::array<VideoCanvas*,2> canvases_{};
    std::array<captureiq::SourceList*,2> lists_{};
    QStackedWidget* listStack_{};
    QTabBar* tabs_{};
    VideoCanvas* canvas_{};
    clipcore::SourceSelection& selection(){return selections_[active_];}
    captureiq::CoupledOutput outputs_;
    captureiq::LiveCamera camera_;
    QTimer* outputTimer_{};
    QTimer* analysisTimer_{};
    QLabel* analysisStatus_{};
    captureiq::HighlightWorker analysis_;
    captureiq::ReelExporter reelExporter_;
    QLabel* reelStatus_{};
    QTimer* reelTimer_{};
    std::vector<uint64_t> reelMarkers_;
    uint64_t reelWatermark_{};
    std::optional<captureiq::ReelExporter::Job> pendingReel_;
    void collectReelMarkers(){
        auto marks=analysis_.takeMarkers();
        for(auto mark:marks)if(mark>reelWatermark_)reelMarkers_.push_back(mark);
        if(reelMarkers_.size()>2048)reelMarkers_.erase(reelMarkers_.begin(),reelMarkers_.end()-2048);
    }
    void reelMessage(const QString& text){if(reelStatus_){reelStatus_->setText(text);reelStatus_->show();}}
    void requestReplaySave(bool automatic=false){
        if(!exportSettings_.autoReels||!exportSettings_.video||!analysisRunning_){if(!automatic)outputs_.saveReplay();return;}
        collectReelMarkers();
        if(pendingReel_||outputs_.replayWriting()||outputs_.replayStopping())return;
        auto marks=automatic?clipcore::matureMarkers(reelMarkers_,outputs_.replayClock()):reelMarkers_;
        if(automatic&&marks.empty())return;
        if(reelMarkers_.empty()){reelMessage(tr("Keine neuen Highlight-Kandidaten · kein zusätzliches Replay gespeichert"));return;}
        if(!reelExporter_.available()||!reelExporter_.canQueue()){
            reelMessage(tr("Export nicht bereit (FFmpeg oder Warteschlange) · keine zusätzliche Datei"));return;
        }
        if(!QFileInfo(exportSettings_.directory).isDir()){
            reelMessage(tr("Exportordner nicht verfügbar · bitte Einstellungen prüfen"));return;
        }
        captureiq::ReelExporter::Job job;
        job.folder=exportSettings_.directory;job.marks=std::move(marks);
        // XML is not yet implemented: keep the original whenever it is selected.
        job.keepRaw=exportSettings_.keepRaw||exportSettings_.xml;
        if(outputs_.saveReplay()){pendingReel_=std::move(job);reelMessage(tr("Highlight-Replay wird gespeichert"));}
    }
    void collectSavedReels(){
        for(auto& saved:outputs_.takeSavedReplays()){
            if(!pendingReel_)continue;
            auto job=std::move(*pendingReel_);pendingReel_.reset();
            job.raw=saved.path;job.endNs=saved.videoEndNs;
            if(!job.endNs){reelMessage(tr("Replay-Zeitstempel fehlt · Rohdatei behalten"));continue;}
            job.marks.erase(std::remove_if(job.marks.begin(),job.marks.end(),[&](uint64_t t){return t>job.endNs;}),job.marks.end());
            if(job.marks.empty()){reelMessage(tr("Keine passenden Zeitmarken · Rohdatei behalten"));continue;}
            const auto reserved=*std::max_element(job.marks.begin(),job.marks.end());
            if(!reelExporter_.enqueue(std::move(job))){reelMessage(tr("Exportwarteschlange voll · Rohdatei behalten"));continue;}
            reelWatermark_=std::max(reelWatermark_,reserved);
            reelMarkers_.erase(std::remove_if(reelMarkers_.begin(),reelMarkers_.end(),[&](uint64_t t){return t<=reelWatermark_;}),reelMarkers_.end());
            reelMessage(tr("Reel-Export vorgemerkt · wartet bis OBS-Ausgaben beendet sind"));
        }
        if(pendingReel_&&!outputs_.replaying()){pendingReel_.reset();reelMessage(tr("Replay beendet · Rohdatei bleibt erhalten"));}
    }
    void pumpReels(){
        if(!reelExporter_.busy())return;
        const bool allowed=frontendReady_&&!obs_frontend_streaming_active()&&!obs_frontend_recording_active()&&!obs_frontend_replay_buffer_active()&&!obs_frontend_virtualcam_active()&&!outputs_.busy()&&!camera_.busy();
        const auto before=reelExporter_.status();reelExporter_.pump(allowed);
        if(reelExporter_.busy()||before!=reelExporter_.status())reelMessage(reelExporter_.status());
    }

    captureiq::GameplaySampler gameplaySampler_;
    QString analysisSource_,analysisNames_,gameSettingsPath_;
    captureiq::GameSettings gameSettings_;
    clipcore::GameProfile analysisProfile_=clipcore::GameProfile::CodMultiplayer;
    clipcore::GameProfileGate profileGate_;
    uint64_t profileSamples_{};
    std::chrono::steady_clock::time_point nextProfileProbe_{};
    QString profileLabel()const{
        switch(analysisProfile_){
            case clipcore::GameProfile::CodMultiplayer:return tr("CoD Multiplayer");
            case clipcore::GameProfile::CodWarzone:return tr("CoD Warzone");
            case clipcore::GameProfile::Battlefield:return tr("Battlefield · Profil in Vorbereitung");
            default:return tr("Spiel wird gesucht");
        }
    }
    void applyGameProfile(clipcore::GameProfile profile){
        analysisProfile_=profile;analysisNames_=gameSettings_.names(profile);
        analysisRegion_=profile==clipcore::GameProfile::CodMultiplayer?clipcore::AnalysisRegion::MultiplayerFeed:clipcore::AnalysisRegion::Center;
        if(!clipcore::supported(profile))analysisRegion_=clipcore::AnalysisRegion::Full;
    }
    clipcore::AnalysisRegion analysisRegion_=clipcore::AnalysisRegion::MultiplayerFeed;
    int analysisFps_=1;
    uint64_t analysisSerial_{},analysisFirstTime_{},analysisMarkers_{},analysisFeedMarkers_{};
    bool analysisRunning_{};
    void stopAnalysis(){
        if(analysisTimer_)analysisTimer_->stop();
        collectReelMarkers();analysisRunning_=false;gameplaySampler_.stop();analysis_.stop();collectReelMarkers();
        if(analysisStatus_)analysisStatus_->hide();
    }
    bool startAnalysis(){
#ifndef __APPLE__
        return false;
#else
        if(analysisRunning_)return true;
        std::vector<std::string> names;
        if(!analysisSource_.isEmpty()&&(analysisRegion_==clipcore::AnalysisRegion::Left||analysisRegion_==clipcore::AnalysisRegion::Right||analysisRegion_==clipcore::AnalysisRegion::MultiplayerFeed)){
            for(const auto& name:analysisNames_.split(',',Qt::SkipEmptyParts)){
                if(names.size()>=8)break;
                names.push_back(name.trimmed().toStdString());
            }
        }
        const bool cod=clipcore::supported(analysisProfile_);
        if(!analysis_.start(std::move(names),cod&&analysisProfile_==clipcore::GameProfile::CodWarzone,cod&&analysisProfile_==clipcore::GameProfile::CodMultiplayer))return false;
        profileSamples_=0;nextProfileProbe_={};
        if(!analysisSource_.isEmpty()&&!gameplaySampler_.start(analysisSource_,analysisRegion_,analysisFps_)){
            analysis_.stop();return false;
        }
        analysisSerial_=analysisFirstTime_=analysisMarkers_=analysisFeedMarkers_=0;
        analysisRunning_=true;analysisStatus_->show();
        analysisTimer_->setInterval(analysisSource_.isEmpty()?500:250);
        analysisTimer_->start();
        blog(LOG_INFO,"[CaptureIQ KI-Test] started: %s, region %d, %d fps",analysisSource_.isEmpty()?"preview":"gameplay",int(analysisRegion_),analysisSource_.isEmpty()?2:analysisFps_);
        return true;
#endif
    }
    void pollAnalysis(){
        if(!analysisRunning_)return;
        collectReelMarkers();
        const auto stats=analysis_.stats();
        if(gameSettings_.automatic&&stats.profileSamples!=profileSamples_){
            profileSamples_=stats.profileSamples;
            const auto next=profileGate_.observe(stats.observedProfile);
            if(stats.observedProfile!=clipcore::GameProfile::Unknown&&stats.observedProfile!=analysisProfile_)nextProfileProbe_=std::chrono::steady_clock::now()+std::chrono::seconds(2);
            if(next!=analysisProfile_){
                stopAnalysis();applyGameProfile(next);
                if(!startAnalysis()){analysisStatus_->setText(tr("Spielprofil konnte nicht aktiviert werden."));analysisStatus_->show();}
                return;
            }
        }
        const bool gameplay=!analysisSource_.isEmpty();
        if(gameplay&&gameplaySampler_.errors()>=3){
            blog(LOG_WARNING,"[CaptureIQ KI-Test] stopped after repeated source sampling errors");
            stopAnalysis();analysisStatus_->setText(tr("KI-Test gestoppt: Gameplay-Bild konnte nicht gelesen werden."));analysisStatus_->show();
            return;
        }
        if(stats.consecutiveErrors>=3){
            blog(LOG_WARNING,"[CaptureIQ KI-Test] stopped after repeated Vision errors: %s",stats.lastError.c_str());
            stopAnalysis();
            analysisStatus_->setText(tr("KI-Test gestoppt: lokale Texterkennung fehlgeschlagen. Details im OBS-Log."));
            analysisStatus_->show();
            return;
        }
        if(stats.markers!=analysisMarkers_){
            analysisMarkers_=stats.markers;
            const auto time=stats.lastTimestamp;
            const auto seconds=time>=analysisFirstTime_?double(time-analysisFirstTime_)/1e9:0.0;
            blog(LOG_INFO,"[CaptureIQ KI-Test] %s at %.2f s (OBS frame time %llu ns)",
                stats.lastKind==clipcore::HighlightKind::TeamWipe?"Team-Wipe-Kandidat":"Eliminierungs-Kandidat",
                seconds,static_cast<unsigned long long>(time));
        }
        if(stats.feedMarkers!=analysisFeedMarkers_){
            const auto count=stats.feedMarkers-analysisFeedMarkers_;analysisFeedMarkers_=stats.feedMarkers;
            blog(LOG_INFO,"[CaptureIQ KI-Test] %llu new player-name feed candidates (OBS frame time %llu ns)",
                static_cast<unsigned long long>(count),static_cast<unsigned long long>(stats.lastFeedTimestamp));
        }
        const bool available=ready_&&frontendReady_&&(gameplay?gameplaySampler_.active():
            (active_==Shorts&&dockTabActive_&&isVisible()&&preview_->isChecked()));
        if(gameplay&&!available){QImage stale;uint64_t time=0;gameplaySampler_.take(stale,time);}
        if(available){
            QImage image;uint64_t time=0;
            bool probe=false;
            const bool sampled=gameplay?gameplaySampler_.take(image,time,&probe):canvases_[Shorts]->tryAnalysisSample(analysisSerial_,image,time);
            if(sampled){
                if(!analysisFirstTime_)analysisFirstTime_=time;
                analysis_.submit(std::move(image),time,probe);
            }
            if(gameplay&&analysis_.readyForSample()){
                const auto now=std::chrono::steady_clock::now();
                const bool identify=gameSettings_.automatic&&now>=nextProfileProbe_;
                if(identify){if(gameplaySampler_.request(true))nextProfileProbe_=now+std::chrono::seconds(clipcore::supported(analysisProfile_)?15:3);}
                else if(clipcore::supported(analysisProfile_))gameplaySampler_.request();
            }
        }
        analysisStatus_->setText(tr("%8 · %1 · HUD %2 · Feed %3 · %4 Bilder · %5 ms · %6 übersprungen · %7 Fehler")
            .arg(available?(gameplay?tr("Gameplay"):tr("Shorts")):(gameplay?tr("Warte auf aktive Quelle"):tr("Warte auf Shorts-Vorschau")))
            .arg(qulonglong(stats.markers)).arg(qulonglong(stats.feedMarkers)).arg(qulonglong(stats.samples))
            .arg(stats.lastMs,0,'f',0).arg(qulonglong(stats.skipped)).arg(qulonglong(stats.errors+(gameplay?gameplaySampler_.errors():0))).arg(profileLabel()));
    }
    QStackedWidget* stack_;
    captureiq::SourceList* layers_{};
    QToolButton* preview_;
    QToolButton* add_{};
    QToolButton* cameraButton_{};
    bool ready_{};
    bool frontendReady_{};
    bool frontendLoaded_{};
    clipcore::OutputMode recordMode_{clipcore::OutputMode::Automatic},replayMode_{clipcore::OutputMode::Automatic};
    QWidget* manualRow_{};
    QToolButton* recordManual_{};
    QToolButton* replayManual_{};
    QToolButton* saveManualReplay_{};
    bool pending_{};
    std::array<QString,2> savedJson_;
    static constexpr const char* layoutKeys[2]={"captureiq_shorts_layout_v1","captureiq_live_layout_v1"};
    static constexpr const char* resolutionKeys[2]={"captureiq_shorts_resolution_mode","captureiq_live_resolution_mode"};
    static constexpr const char* widthKeys[2]={"captureiq_shorts_resolution_width","captureiq_live_resolution_width"};
    static constexpr const char* fpsNumKeys[2]={"captureiq_shorts_fps_num","captureiq_live_fps_num"};
    static constexpr const char* fpsDenKeys[2]={"captureiq_shorts_fps_den","captureiq_live_fps_den"};
    enum ResolutionMode { Recording=0,Base=1,Manual=2 };
    std::array<ResolutionMode,2> resolutionModes_{Recording,Recording};
    std::array<int,2> manualWidths_{1080,1080};
    std::array<clipcore::FrameRate,2> customFps_{};
    QToolButton* settingsButton_{};
    CompactFormatLabel* format_{};
    unsigned collectionRevision_{};
    QLabel* status_{};
    QTimer* timer_;
    QLabel* updateLink_{};
    QTimer* updateTimer_{};
    QTimer* updateResultTimer_{};
    std::atomic_bool updateCancelled_{false};
    bool updateStopping_{};
    std::future<captureiq::UpdateHttpResult> updateFuture_;
    QString updateTag_;
    QPointer<QPushButton> manualUpdateButton_;
    QPointer<QLabel> manualUpdateStatus_;
    bool manualUpdatePending_{};
    bool dockTabActive_{true};
    static clipcore::CanvasSize recordingSize(const obs_video_info& video){
        uint32_t w=video.output_width,h=video.output_height;
        // The global video output may be overridden by advanced recording scaling.
        if(auto* config=obs_frontend_get_profile_config()){
            const auto value=[&](const char* section,const char* key){
                return QString::fromUtf8(config_get_string(config,section,key));
            };
            if(value("Output","Mode").compare("Advanced",Qt::CaseInsensitive)==0){
                QString override;
                if(value("AdvOut","RecType").compare("FFmpeg",Qt::CaseInsensitive)==0){
                    if(config_get_bool(config,"AdvOut","FFRescale"))override=value("AdvOut","FFRescaleRes");
                }else if(value("AdvOut","RecEncoder").compare("none",Qt::CaseInsensitive)==0){
                    if(config_get_int(config,"AdvOut","RescaleFilter")!=OBS_SCALE_DISABLE)
                        override=value("AdvOut","RescaleRes");
                }else if(config_get_int(config,"AdvOut","RecRescaleFilter")!=OBS_SCALE_DISABLE){
                    override=value("AdvOut","RecRescaleRes");
                }
                static const QRegularExpression pattern(QStringLiteral("^([0-9]+)x([0-9]+)$"));
                const auto match=pattern.match(override.trimmed());
                if(match.hasMatch()){
                    bool wok=false,hok=false;
                    auto rw=match.captured(1).toUInt(&wok),rh=match.captured(2).toUInt(&hok);
                    if(wok&&hok&&rw&&rh){w=rw;h=rh;}
                }
            }
        }
        return clipcore::portrait_resolution(w,h);
    }
    void applyResolutionFor(int mode){
        auto* c=canvases_[mode];
        if(!c||(mode==Shorts?outputs_.busy():camera_.busy()))return;
        auto size=c->canvasSize();
        if(resolutionModes_[mode]==Manual)size=clipcore::portrait_resolution(manualWidths_[mode],manualWidths_[mode]);
        else{
            obs_video_info video{};
            if(obs_get_video_info(&video))
                size=resolutionModes_[mode]==Base?clipcore::portrait_resolution(video.base_width,video.base_height):
                    (mode==Shorts?recordingSize(video):clipcore::portrait_resolution(video.output_width,video.output_height));
        }
        c->setCanvasSize(size);
    }
    bool outputBusy(int mode)const{return mode==Shorts?outputs_.busy():camera_.busy();}
    static clipcore::FrameRate globalRate(){
        obs_video_info video{};
        if(!obs_get_video_info(&video))return {};
        return {video.fps_num,video.fps_den};
    }
    uint32_t recordingDivisor()const{
        // During obs_module_load the frontend output handler does not exist yet.
        // Never query its recording/replay output just to render a UI label.
        // The coupled output remembers the divisor once a real output starts.
        return outputs_.displayFrameRateDivisor();
    }
    clipcore::FrameRate requestedRate(int mode)const{
        return resolutionModes_[mode]==Manual?customFps_[mode]:clipcore::FrameRate{};
    }
    static QString fpsText(clipcore::FrameRate rate){
        if(!rate.valid())return QStringLiteral("—");
        return QString::number(double(rate.num)/rate.den,'f',rate.num%rate.den?2:0);
    }
    void applyResolution(){
        if(!format_||!canvas_)return;
        applyResolutionFor(Shorts);applyResolutionFor(Live);
        const auto size=canvas_->canvasSize();
        const auto global=globalRate();
        const auto requested=requestedRate(active_);
        const auto rate=requested.valid()?requested:clipcore::divided(global,active_==Shorts?recordingDivisor():1);
        const auto fps=requested.valid()&&!clipcore::frame_divisor(global,requested)?tr("FPS nicht verfügbar"):tr("%1 FPS").arg(fpsText(rate));
        const auto text=tr("%1 × %2 · %3").arg(size.width).arg(size.height).arg(fps);
        format_->setCompactText(text,tr("9:16 · %1\nCaptureIQ %2 (Build %3.%4)").arg(text).arg(QStringLiteral(CAPTUREIQ_VERSION)).arg(CAPTUREIQ_BUILD).arg(CAPTUREIQ_BUILD_ATTEMPT));
    }
    void showSettings(){
        if(!ready_||!frontendReady_)return;
        const auto revision=collectionRevision_;
        QDialog dialog(this);
        dialog.setWindowTitle(tr("CaptureIQ – Einstellungen"));
        auto* root=new QVBoxLayout(&dialog);
        auto* pages=new QTabWidget(&dialog);
        root->addWidget(pages,1);
        dialog.resize(510,650);
        // Keep the content accessible even on small displays or large OBS fonts.
        auto addPage=[pages](QWidget* page,const QString& name){
            auto* scroll=new QScrollArea(pages);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setWidgetResizable(true);
            scroll->setWidget(page);
            pages->addTab(scroll,name);
            return scroll;
        };
        struct Page {
            QCheckBox* inherit{};
            QSpinBox* width{};
            QLabel* size{};
            QComboBox* fps{};
            bool busy{};
        };
        std::array<Page,2> fields{};
        QComboBox* recordModeBox=nullptr;
        QComboBox* replayModeBox=nullptr;
        const auto global=globalRate();
        for(int mode=0;mode<2;++mode){
            auto& field=fields[mode];
            auto* page=new QWidget(pages);
            auto* layout=new QVBoxLayout(page);
            auto* form=new QFormLayout;
            field.busy=outputBusy(mode);
            field.inherit=new QCheckBox(tr("Globale OBS-Einstellungen übernehmen"),page);
            field.inherit->setChecked(resolutionModes_[mode]!=Manual);
            layout->addWidget(field.inherit);
            obs_video_info video{};
            auto autoSize=canvases_[mode]->canvasSize();
            if(obs_get_video_info(&video))autoSize=mode==Shorts?recordingSize(video):clipcore::portrait_resolution(video.output_width,video.output_height);
            const auto autoRate=clipcore::divided(global,mode==Shorts?recordingDivisor():1);
            auto* globalInfo=new QLabel(tr("%1 × %2 · %3 FPS (9:16)").arg(autoSize.width).arg(autoSize.height).arg(fpsText(autoRate)),page);
            layout->addWidget(globalInfo);
            field.width=new QSpinBox(page);
            field.width->setRange(180,4320);field.width->setSingleStep(18);
            field.width->setValue(manualWidths_[mode]);
            form->addRow(tr("Breite (Pixel)"),field.width);
            field.size=new QLabel(page);form->addRow(tr("Auflösung"),field.size);
            auto updateSize=[width=field.width,label=field.size]{
                const auto size=clipcore::portrait_resolution(uint32_t(width->value()),uint32_t(width->value()));
                label->setText(QStringLiteral("%1 × %2 (9:16)").arg(size.width).arg(size.height));
            };
            connect(field.width,qOverload<int>(&QSpinBox::valueChanged),page,[updateSize](int){updateSize();});
            updateSize();
            field.fps=new QComboBox(page);
            field.fps->addItem(tr("OBS-Bildrate (%1 FPS)").arg(fpsText(autoRate)));
            std::vector<clipcore::FrameRate> rates{{}};
            for(uint32_t divisor=1;divisor<=8;++divisor){
                const auto rate=clipcore::divided(global,divisor);
                if(!rate.valid()||double(rate.num)/rate.den<10)continue;
                rates.push_back(rate);
                field.fps->addItem(tr("%1 FPS").arg(fpsText(rate)));
            }
            const auto saved=customFps_[mode];
            int selected=0;
            if(saved.valid()){
                for(size_t i=1;i<rates.size();++i)if(clipcore::same_rate(saved,rates[i]))selected=int(i);
                if(!selected){
                    selected=int(rates.size());rates.push_back(saved);
                    field.fps->addItem(tr("%1 FPS – derzeit nicht verfügbar").arg(fpsText(saved)));
                }
            }
            for(size_t i=0;i<rates.size();++i){
                field.fps->setItemData(int(i),qulonglong(rates[i].num),Qt::UserRole);
                field.fps->setItemData(int(i),qulonglong(rates[i].den),Qt::UserRole+1);
            }
            field.fps->setCurrentIndex(selected);
            form->addRow(tr("Bildrate"),field.fps);
            layout->addLayout(form);
            auto* hint=new QLabel(tr("Die verfügbaren Bildraten richten sich nach den globalen OBS-Einstellungen."),page);
            hint->setWordWrap(true);layout->addWidget(hint);
            if(mode==Shorts){
                auto* group=new QGroupBox(tr("Aufnahme && Replay"),page);
                auto* groupLayout=new QVBoxLayout(group);
                auto* groupForm=new QFormLayout;
                groupForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
                groupLayout->addLayout(groupForm);
                auto makeMode=[&](clipcore::OutputMode current){
                    auto* box=new QComboBox(group);
                    box->addItem(tr("Automatisch mit OBS"),int(clipcore::OutputMode::Automatic));
                    box->addItem(tr("Manuell"),int(clipcore::OutputMode::Manual));
                    box->addItem(tr("Deaktiviert"),int(clipcore::OutputMode::Disabled));
                    box->setCurrentIndex(int(current));box->setEnabled(!field.busy);
                    return box;
                };
                recordModeBox=makeMode(recordMode_);replayModeBox=makeMode(replayMode_);
                groupForm->addRow(tr("Aufnahme"),recordModeBox);
                groupForm->addRow(tr("Replay-Puffer"),replayModeBox);
                auto* modeHelp=new QLabel(tr("Manuell: Start im Dock. Erfordert den erweiterten OBS-Ausgabemodus mit eigenem Aufnahmeencoder."),group);
                modeHelp->setWordWrap(true);
                modeHelp->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);
                groupLayout->addWidget(modeHelp);
                layout->addWidget(group);
            }
            if(field.busy){
                auto* running=new QLabel(tr("Ausgabe läuft. Zum Ändern zuerst die Ausgabe beenden."),page);
                running->setWordWrap(true);layout->addWidget(running);
            }
            layout->addStretch();
            auto enable=[inherit=field.inherit,width=field.width,fps=field.fps,busy=field.busy]{
                const bool enabled=!busy&&!inherit->isChecked();width->setEnabled(enabled);fps->setEnabled(enabled);
            };
            field.inherit->setEnabled(!field.busy);
            connect(field.inherit,&QCheckBox::toggled,page,[enable](bool){enable();});
            enable();
            addPage(page,mode==Shorts?tr("Shorts / Aufnahme"):tr("Live / Kamera"));
        }
        auto* exportPage=new QWidget(pages);
        auto* exportLayout=new QVBoxLayout(exportPage);
        auto* exportLabel=new QLabel(tr("Ordner für fertige Videos und XML-Dateien"),exportPage);
        exportLayout->addWidget(exportLabel);
        auto* pathRow=new QHBoxLayout;
        auto* exportPath=new QLineEdit(exportSettings_.directory,exportPage);
        exportLabel->setBuddy(exportPath);
        auto* browse=new QPushButton(tr("Auswählen…"),exportPage);
        pathRow->addWidget(exportPath,1);pathRow->addWidget(browse);
        exportLayout->addLayout(pathRow);
        connect(browse,&QPushButton::clicked,exportPage,[&]{
            const auto directory=QFileDialog::getExistingDirectory(&dialog,tr("Exportordner auswählen"),exportPath->text());
            if(!directory.isEmpty())exportPath->setText(directory);
        });
        auto* formatGroup=new QGroupBox(tr("Exportformat"),exportPage);
        auto* formatLayout=new QVBoxLayout(formatGroup);
        auto* exportVideo=new QCheckBox(tr("Fertiges Video"),formatGroup);
        auto* exportXml=new QCheckBox(tr("Bearbeitbare XML-Timeline"),formatGroup);
        exportVideo->setChecked(exportSettings_.video);
        exportXml->setChecked(exportSettings_.xml);
        formatLayout->addWidget(exportVideo);
        formatLayout->addWidget(exportXml);
        auto* autoReels=new QCheckBox(tr("Highlights automatisch sichern und Reels erstellen (Test)"),formatGroup);
        auto* keepRaw=new QCheckBox(tr("CaptureIQ-Rohdatei behalten"),formatGroup);
        autoReels->setChecked(exportSettings_.autoReels);autoReels->setEnabled(!outputs_.replaying());keepRaw->setChecked(exportSettings_.keepRaw);
        formatLayout->addWidget(autoReels);formatLayout->addWidget(keepRaw);
        auto* testHint=new QLabel(tr("Highlights werden automatisch aus einem privaten 90-Sekunden-Puffer gesichert. Der normale OBS-Puffer bleibt unverändert. Export erst nach Ende der OBS-Ausgaben. XML wird noch nicht erzeugt; bei gewähltem XML bleibt die Rohdatei erhalten. Ohne neue Kandidaten wird kein zusätzliches Shorts-Replay gespeichert."),formatGroup);
        testHint->setWordWrap(true);formatLayout->addWidget(testHint);
        exportLayout->addWidget(formatGroup);

        auto* xmlGroup=new QGroupBox(tr("XML-Timeline"),exportPage);
        auto* xmlLayout=new QVBoxLayout(xmlGroup);
        auto* xmlForm=new QFormLayout;
        xmlForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
        auto* editor=new QComboBox(xmlGroup);
        editor->addItem(tr("DaVinci Resolve"),int(captureiq::ExportEditor::Resolve));
        editor->addItem(tr("Adobe Premiere Pro"),int(captureiq::ExportEditor::Premiere));
        editor->addItem(tr("Final Cut Pro"),int(captureiq::ExportEditor::FinalCut));
        editor->setCurrentIndex(editor->findData(int(exportSettings_.editor)));
        xmlForm->addRow(tr("Schnittprogramm"),editor);
        auto makeHandle=[xmlGroup,xmlForm](const QString& name,int current){
            auto* spin=new QSpinBox(xmlGroup);
            spin->setRange(0,captureiq::maxExportHandleSeconds);
            spin->setSuffix(QStringLiteral(" s"));
            spin->setValue(current);
            xmlForm->addRow(name,spin);
            return spin;
        };
        auto* preRoll=makeHandle(tr("Vorlauf"),exportSettings_.preRoll);
        auto* postRoll=makeHandle(tr("Nachlauf"),exportSettings_.postRoll);
        xmlLayout->addLayout(xmlForm);
        auto* durationInfo=new QLabel(xmlGroup);
        durationInfo->setWordWrap(true);
        durationInfo->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);
        xmlLayout->addWidget(durationInfo);
        auto updateDuration=[=]{
            durationInfo->setText(tr("Beispiel: 30 s Reel + %1 s Vorlauf + %2 s Nachlauf = bis zu %3 s Timeline. Nur vorhandenes Material; das fertige Reel bleibt unverändert.")
                .arg(preRoll->value()).arg(postRoll->value()).arg(30+preRoll->value()+postRoll->value()));
        };
        connect(preRoll,qOverload<int>(&QSpinBox::valueChanged),xmlGroup,[updateDuration](int){updateDuration();});
        connect(postRoll,qOverload<int>(&QSpinBox::valueChanged),xmlGroup,[updateDuration](int){updateDuration();});
        connect(exportXml,&QCheckBox::toggled,xmlGroup,&QWidget::setEnabled);
        xmlGroup->setEnabled(exportXml->isChecked());
        updateDuration();
        exportLayout->addWidget(xmlGroup);
        auto* exportHint=new QLabel(tr("OBS-Aufnahmen und Replay-Dateien bleiben im OBS-Aufnahmeordner. Die Exportoptionen werden gespeichert; die automatische Erstellung von Videos und XML folgt mit der KI-Funktion."),exportPage);
        exportHint->setWordWrap(true);
        exportHint->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);
        exportLayout->addWidget(exportHint);exportLayout->addStretch();
        auto* exportTab=addPage(exportPage,tr("Export"));
        auto* analysisPage=new QWidget(pages);
        auto* aiLayout=new QVBoxLayout(analysisPage);
        auto* aiToggle=new QCheckBox(tr("Echtzeit-Highlight-Test aktivieren"),analysisPage);
        aiToggle->setChecked(analysisRunning_);
#ifndef __APPLE__
        aiToggle->setEnabled(false);
#endif
        aiLayout->addWidget(aiToggle);
        auto* aiForm=new QFormLayout;
        aiForm->setRowWrapPolicy(QFormLayout::WrapLongRows);aiForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        auto* aiSource=new QComboBox(analysisPage);
        aiSource->addItem(tr("Shorts-Vorschau (Vergleich)"),QString());
        std::vector<clipcore::Input> availableSources;
        obs_enum_sources(collect,&availableSources);
        std::sort(availableSources.begin(),availableSources.end(),[](const auto& a,const auto& b){return a.name<b.name;});
        for(const auto& source:availableSources){
            if(!source.video||source.uuid.empty()||source.kind=="group"||source.kind=="scene")continue;
            aiSource->addItem(QString::fromStdString(source.name),QString::fromStdString(source.uuid));
        }
        if(const auto i=aiSource->findData(analysisSource_);i>=0)aiSource->setCurrentIndex(i);
        aiForm->addRow(tr("Bildquelle"),aiSource);
        auto* autoGame=new QCheckBox(tr("Spiel automatisch erkennen (Test)"),analysisPage);
        autoGame->setChecked(gameSettings_.automatic);aiForm->addRow(autoGame);
        auto* gameBox=new QComboBox(analysisPage);
        gameBox->addItem(tr("CoD Multiplayer"),int(clipcore::GameProfile::CodMultiplayer));
        gameBox->addItem(tr("CoD Warzone"),int(clipcore::GameProfile::CodWarzone));
        gameBox->addItem(tr("Battlefield (in Vorbereitung)"),int(clipcore::GameProfile::Battlefield));
        gameBox->setCurrentIndex(gameBox->findData(int(gameSettings_.manual)));
        aiForm->addRow(tr("Spielprofil / Name"),gameBox);
        auto* aiNames=new QLineEdit(gameSettings_.names(gameSettings_.manual),analysisPage);
        aiNames->setPlaceholderText(tr("Spielername(n), durch Komma getrennt"));aiNames->setMaxLength(200);aiNames->setMinimumWidth(140);aiNames->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        aiForm->addRow(tr("Spielername(n)"),aiNames);
        captureiq::GameSettings editedGames=gameSettings_;
        auto editProfile=gameSettings_.manual;
        auto storeName=[&]{if(editProfile==clipcore::GameProfile::Battlefield)editedGames.battlefieldName=aiNames->text().trimmed();else editedGames.codName=aiNames->text().trimmed();};
        connect(gameBox,qOverload<int>(&QComboBox::currentIndexChanged),analysisPage,[&](int){
            storeName();editProfile=clipcore::GameProfile(gameBox->currentData().toInt());aiNames->setText(editedGames.names(editProfile));
        });
        auto* aiRate=new QComboBox(analysisPage);
        aiRate->addItem(tr("1 Bild/s (sparsam)"),1);aiRate->addItem(tr("2 Bilder/s"),2);
        aiRate->setCurrentIndex(aiRate->findData(analysisFps_));aiForm->addRow(tr("Bilderkennung"),aiRate);
        aiLayout->addLayout(aiForm);
        auto* aiHint=new QLabel(tr("Spielernamen werden pro Spiel gespeichert. Automatik erkennt eindeutige Titel und Menüs aus der Game-Quelle; bei unklaren Bildern bleibt das zuletzt erkannte Profil aktiv. Battlefield kann bereits konfiguriert werden, die Highlight-Erkennung dafür folgt. Der KI-Test muss nach OBS-Neustart wieder aktiviert werden."),analysisPage);
        aiHint->setWordWrap(true);
        aiLayout->addWidget(aiHint);aiLayout->addStretch();
        addPage(analysisPage,tr("KI-Test"));
        pages->setCurrentIndex(active_);
        auto* updates=new QPushButton(tr("Nach Updates suchen"),&dialog);
        manualUpdateButton_=updates;
        auto* manualUpdateLabel=new QLabel(&dialog);
        manualUpdateLabel->setWordWrap(true);manualUpdateLabel->setOpenExternalLinks(false);
        manualUpdateLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse|Qt::LinksAccessibleByKeyboard);
        manualUpdateLabel->hide();manualUpdateStatus_=manualUpdateLabel;
        connect(updates,&QPushButton::clicked,&dialog,[this]{checkForUpdate(true);});
        connect(manualUpdateLabel,&QLabel::linkActivated,&dialog,[this](const QString&){openUpdateInstaller();});
        root->addWidget(updates,0,Qt::AlignLeft);
        root->addWidget(manualUpdateLabel);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        root->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
            if(!ready_||!frontendReady_||revision!=collectionRevision_){dialog.reject();return;}
            for(int mode=0;mode<2;++mode){
                const auto& f=fields[mode];
                if(f.busy)continue;
                if(outputBusy(mode)){
                    QMessageBox::warning(&dialog,tr("Ausgabe aktiv"),tr("Bitte laufende Ausgaben vor dem Speichern beenden."));return;
                }
                const clipcore::FrameRate selected{uint32_t(f.fps->currentData(Qt::UserRole).toULongLong()),uint32_t(f.fps->currentData(Qt::UserRole+1).toULongLong())};
                if(!f.inherit->isChecked()&&selected.valid()&&!clipcore::frame_divisor(globalRate(),selected)){
                    pages->setCurrentIndex(mode);
                    QMessageBox::warning(&dialog,tr("Bildrate nicht verfügbar"),tr("Bitte eine Bildrate wählen, die zum globalen OBS-Takt passt."));return;
                }
            }
            captureiq::ExportSettings next=exportSettings_;
            const auto destination=exportPath->text().trimmed();
            next.directory=destination.isEmpty()?QString():QDir::cleanPath(destination);
            next.video=exportVideo->isChecked();
            next.xml=exportXml->isChecked();
            next.autoReels=autoReels->isChecked();next.keepRaw=keepRaw->isChecked();
            if(next.directory!=exportSettings_.directory&&outputs_.busy()){QMessageBox::warning(&dialog,tr("Ausgabe aktiv"),tr("Bitte zuerst CaptureIQ-Aufnahme und Replay-Puffer stoppen, um den Content-Ordner zu ändern."));return;}
            if(next.autoReels!=exportSettings_.autoReels&&outputs_.replaying()){QMessageBox::warning(&dialog,tr("Replay aktiv"),tr("Bitte zuerst den Replay-Puffer stoppen."));return;}
            if(next.autoReels&&!next.video){QMessageBox::warning(&dialog,tr("Highlight-Reels"),tr("Für den Test muss Fertiges Video aktiviert sein."));return;}
            next.editor=captureiq::ExportEditor(editor->currentData().toInt());
            next.preRoll=preRoll->value();
            next.postRoll=postRoll->value();
            if(!next.video&&!next.xml){
                pages->setCurrentWidget(exportTab);
                QMessageBox::warning(&dialog,tr("Exportformat"),tr("Bitte mindestens ein Exportformat auswählen."));
                return;
            }
            if(!(next==exportSettings_)){
                const auto error=captureiq::saveExportSettings(exportConfigPath_,next,next.directory!=exportSettings_.directory);
                if(error!=captureiq::ExportPathError::None){
                    pages->setCurrentWidget(exportTab);
                    QMessageBox::warning(&dialog,tr("Export"),
                        error==captureiq::ExportPathError::InvalidDirectory
                        ?tr("Bitte einen vorhandenen, beschreibbaren Ordner auswählen.")
                        :tr("Die Exporteinstellungen konnten nicht gespeichert werden."));
                    return;
                }
                exportSettings_=next;outputs_.setAutomaticReels(next.autoReels);outputs_.setContentDirectory(next.directory);
            }
            for(int mode=0;mode<2;++mode){
                const auto& f=fields[mode];if(f.busy)continue;
                resolutionModes_[mode]=f.inherit->isChecked()?Recording:Manual;
                manualWidths_[mode]=clipcore::portrait_resolution(uint32_t(f.width->value()),uint32_t(f.width->value())).width;
                customFps_[mode]={uint32_t(f.fps->currentData(Qt::UserRole).toULongLong()),uint32_t(f.fps->currentData(Qt::UserRole+1).toULongLong())};
            }
            if(!fields[Shorts].busy){
                recordMode_=clipcore::output_mode(recordModeBox->currentData().toInt());
                replayMode_=clipcore::output_mode(replayModeBox->currentData().toInt());
            }
            const auto source=aiSource->currentData().toString();
            storeName();editedGames.manual=editProfile;editedGames.source=source;
            editedGames.automatic=autoGame->isChecked();editedGames.fps=aiRate->currentData().toInt();
            if(aiToggle->isChecked()&&editedGames.automatic&&source.isEmpty()){
                QMessageBox::warning(&dialog,tr("KI-Test"),tr("Automatische Spielerkennung benötigt die Game-Quelle."));return;
            }
            if(aiToggle->isChecked()&&!editedGames.automatic&&editedGames.manual==clipcore::GameProfile::CodMultiplayer&&editedGames.codName.isEmpty()){
                QMessageBox::warning(&dialog,tr("KI-Test"),tr("Für den Multiplayer-Killfeed bitte deinen CoD-Spielernamen eingeben."));return;
            }
            if(!captureiq::saveGameSettings(gameSettingsPath_,editedGames)){
                QMessageBox::warning(&dialog,tr("Spielprofile"),tr("Spielprofile konnten nicht gespeichert werden."));return;
            }
            const bool changed=source!=analysisSource_||editedGames.automatic!=gameSettings_.automatic||editedGames.manual!=gameSettings_.manual||editedGames.codName!=gameSettings_.codName||editedGames.battlefieldName!=gameSettings_.battlefieldName||editedGames.fps!=analysisFps_;
            if(changed&&analysisRunning_)stopAnalysis();
            gameSettings_=editedGames;analysisSource_=source;analysisFps_=gameSettings_.fps;
            if(changed||!analysisRunning_){
                profileGate_={};applyGameProfile(gameSettings_.automatic?clipcore::GameProfile::Unknown:gameSettings_.manual);
            }
            if(aiToggle->isChecked()&&!analysisRunning_){
                if(!startAnalysis()){
                    QMessageBox::warning(&dialog,tr("KI-Test"),tr("Die lokale Analyse konnte nicht gestartet werden."));
                    aiToggle->setChecked(false);
                }
            }else if(!aiToggle->isChecked())stopAnalysis();
            applyResolution();requestSave();updateTools();updateStatus();dialog.accept();
        });
        const bool accepted=dialog.exec()==QDialog::Accepted;
        manualUpdatePending_=false;
        manualUpdateButton_=nullptr;manualUpdateStatus_=nullptr;
        if(accepted)syncExistingOutputs();
    }
    void updatePreviewButton(bool on){
        if(!preview_)return;
        const auto text=on?tr("Vorschau pausieren"):tr("Vorschau starten");
        preview_->setToolTip(text);preview_->setAccessibleName(text);
        // Use OBS's existing theme classes; standard media icons are fallback.
        const auto icon=QIcon(on?QStringLiteral(":/res/images/media/media_pause.svg"):QStringLiteral(":/res/images/media/media_play.svg"));
        preview_->setIcon(icon.isNull()?preview_->style()->standardIcon(on?QStyle::SP_MediaPause:QStyle::SP_MediaPlay):icon);
        preview_->setProperty("class",on?QStringLiteral("icon-media-pause"):QStringLiteral("icon-media-play"));
        preview_->style()->unpolish(preview_);preview_->style()->polish(preview_);
    }
    void syncPreview() {
        const bool active=preview_->isChecked() && dockTabActive_ && isVisible();
        if(active){stack_->setCurrentWidget(canvas_);canvas_->setPreview(true);}
        else{canvas_->setPreview(false);stack_->setCurrentIndex(0);}
    }
    void openUpdateInstaller(){
        if(updateTag_.isEmpty())return;
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/kreizi94/CaptureIQ/releases/download/%1/CaptureIQ-Shorts-macOS-arm64.pkg").arg(updateTag_)));
    }
    void finishManualUpdate(const QString& message,bool available=false){
        if(!manualUpdatePending_)return;
        manualUpdatePending_=false;
        if(manualUpdateButton_)manualUpdateButton_->setEnabled(true);
        if(manualUpdateStatus_){
            manualUpdateStatus_->setTextFormat(available?Qt::RichText:Qt::PlainText);
            manualUpdateStatus_->setText(available?QStringLiteral("<a href=\"update\">%1</a>").arg(message.toHtmlEscaped()):message);
            manualUpdateStatus_->show();
        }
    }
    void checkForUpdate(bool manual=false) {
        if(manual){
            manualUpdatePending_=true;
            if(manualUpdateButton_)manualUpdateButton_->setEnabled(false);
            if(manualUpdateStatus_){
                manualUpdateStatus_->setTextFormat(Qt::PlainText);
                manualUpdateStatus_->setText(tr("Suche nach Updates …"));manualUpdateStatus_->show();
            }
        }
        if(updateStopping_||!curlReady){
            finishManualUpdate(tr("Updateprüfung derzeit nicht verfügbar."));return;
        }
        // A manual click joins an in-flight automatic check instead of
        // starting a second network request or silently ignoring the user.
        if(updateFuture_.valid())return;
        updateCancelled_=false;
        try{
            updateFuture_=std::async(std::launch::async,[this]{return captureiq::fetchReleases(updateCancelled_);});
            updateResultTimer_->start();
        }catch(const std::exception& e){blog(LOG_WARNING,"[CaptureIQ Shorts] Update worker could not start: %s",e.what());updateTimer_->start(120000);finishManualUpdate(tr("Updateprüfung konnte nicht gestartet werden."));}
    }
    void pollUpdateResult() {
        if(updateStopping_||!updateFuture_.valid()||updateFuture_.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return;
        updateResultTimer_->stop();
        captureiq::UpdateHttpResult result;
        try{result=updateFuture_.get();}
        catch(const std::exception& e){result.error=e.what();}
        if(!result.ok()){
            blog(LOG_WARNING,"[CaptureIQ Shorts] Version check failed: HTTP %ld, %s",result.status,result.error.c_str());
            updateTimer_->start(result.status==403||result.status==429?1800000:120000);
            finishManualUpdate(result.status==403||result.status==429?tr("Updateprüfung vorübergehend begrenzt. Bitte später erneut versuchen."):tr("Updateprüfung fehlgeschlagen. Bitte später erneut versuchen."));
            return;
        }
        QJsonParseError error{};
        const auto doc=QJsonDocument::fromJson(QByteArray::fromStdString(result.body),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isArray()){
            blog(LOG_WARNING,"[CaptureIQ Shorts] Invalid GitHub release response");
            updateTimer_->start(120000);finishManualUpdate(tr("Updateprüfung fehlgeschlagen: ungültige Serverantwort."));return;
        }
        static const QRegularExpression tagPattern(QStringLiteral("^macos-dev-([1-9][0-9]*)-([1-9][0-9]*)$"));
        int bestBuild=CAPTUREIQ_BUILD, bestAttempt=CAPTUREIQ_BUILD_ATTEMPT;
        QString bestTag;
        // GitHub's latest endpoint excludes prereleases; inspect the
        // release list and select the newest compatible published PKG.
        for(const auto& item:doc.array()){
            const auto release=item.toObject();
            if(release.value("draft").toBool())continue;
            const auto tag=release.value("tag_name").toString();
            const auto match=tagPattern.match(tag);
            if(!match.hasMatch())continue;
            bool buildOk=false,attemptOk=false;
            const int build=match.captured(1).toInt(&buildOk);
            const int attempt=match.captured(2).toInt(&attemptOk);
            if(!buildOk||!attemptOk||build<bestBuild||
               (build==bestBuild&&attempt<=bestAttempt))continue;
            bool hasInstaller=false;
            for(const auto& item:release.value("assets").toArray()){
                const auto asset=item.toObject();
                if(asset.value("name").toString()==QStringLiteral("CaptureIQ-Shorts-macOS-arm64.pkg") &&
                   asset.value("state").toString()==QStringLiteral("uploaded") &&
                   asset.value("size").toDouble()>0){
                    hasInstaller=true;break;
                }
            }
            if(!hasInstaller)continue;
            bestBuild=build;bestAttempt=attempt;bestTag=tag;
        }
        updateTag_=bestTag;
        updateLink_->setVisible(!updateTag_.isEmpty());
        if(updateTag_.isEmpty())finishManualUpdate(tr("CaptureIQ ist auf dem neuesten Stand.")); 
        else finishManualUpdate(tr("Update verfügbar, jetzt aktualisieren"),true);

        blog(LOG_INFO,"[CaptureIQ Shorts] Version check OK; installed %s Build %d.%d; %s",
             CAPTUREIQ_VERSION,CAPTUREIQ_BUILD,CAPTUREIQ_BUILD_ATTEMPT,
             updateTag_.isEmpty()?"no newer compatible package":updateTag_.toUtf8().constData());
        updateTimer_->start(1800000);
    }
    void stopUpdateCheck(){
        updateStopping_=true;
        updateCancelled_=true;
        if(updateTimer_)updateTimer_->stop();
        if(updateResultTimer_)updateResultTimer_->stop();
        if(updateFuture_.valid())updateFuture_.wait();
    }
    static constexpr int videoRole=captureiq::videoRole;
    static bool isVideo(QListWidget* list,int row) {
        return row>=0 && row<list->count() && list->item(row)->data(videoRole).toBool();
    }
    bool isVideo(int row) const{return isVideo(layers_,row);}
    static int videoIndex(QListWidget* list,int row) {
        return clipcore::video_index(list->count(),row,[&](int i){return isVideo(list,i);});
    }
    int videoIndex(int row) const{return videoIndex(layers_,row);}
    int rowForVideo(int index) const {
        return clipcore::video_row(layers_->count(),index,[this](int i){return isVideo(i);});
    }
    QString label(const clipcore::Input& x) const {
        auto name=QString::fromStdString(x.name);
        if(x.kind=="group")name+=tr(" (Gruppe)");
        else if(!x.video)name+=tr(" (Audio · OBS)");
        return name;
    }
    void updateTools(){
        if(settingsButton_)settingsButton_->setEnabled(ready_&&frontendReady_);
        if(manualRow_){
            const bool showRecording=active_==Shorts&&clipcore::manual_controls(recordMode_);
            const bool showReplay=active_==Shorts&&clipcore::manual_controls(replayMode_);
            manualRow_->setVisible(showRecording||showReplay);
            recordManual_->setVisible(showRecording);replayManual_->setVisible(showReplay);
            saveManualReplay_->setVisible(showReplay&&outputs_.replaying());
            recordManual_->setText(outputs_.recording()?tr("Aufnahme stoppen"):tr("Aufnahme starten"));
            replayManual_->setText(outputs_.replaying()?tr("Replay stoppen"):tr("Replay starten"));
            recordManual_->setEnabled(ready_&&frontendReady_&&!outputs_.recordingStopping());
            replayManual_->setEnabled(ready_&&frontendReady_&&!outputs_.replayStopping());
            saveManualReplay_->setEnabled(ready_&&frontendReady_&&outputs_.replaying()&&!outputs_.replayStopping());
        }
        if(cameraButton_){
            const QSignalBlocker blocker(cameraButton_);
            cameraButton_->setChecked(camera_.active());
            cameraButton_->setEnabled(ready_&&frontendReady_&&!camera_.stopping());
            cameraButton_->setToolTip(camera_.active()?tr("Virtuelle Kamera (Live) stoppen"):tr("Virtuelle Kamera (Live) starten"));
        }
        if(add_)add_->setEnabled(ready_&&std::any_of(selection().inputs().begin(),selection().inputs().end(),
            [this](const auto& x){return !selection().selected(x.uuid);}));
    }
    int rowForUuid(const QString& uuid)const{
        for(int i=0;i<layers_->count();++i)if(layers_->item(i)->data(Qt::UserRole).toString()==uuid)return i;
        return -1;
    }
    void refreshLayerLabelFor(int mode,int row){
        auto* list=lists_[mode];auto* c=canvases_[mode];
        if(row<0||row>=list->count())return;
        const QSignalBlocker blocker(list);
        auto* item=list->item(row);
        const auto id=item->data(Qt::UserRole).toString().toStdString();
        for(const auto& x:selections_[mode].inputs())if(x.uuid==id){
            const int v=videoIndex(list,row);
            if(v>=0){
                item->setData(captureiq::visibleRole,c->layerVisible(v));
                item->setData(captureiq::lockedRole,c->layerLocked(v));
                item->setToolTip(tr("Auge: Sichtbarkeit · Schloss: Position und Größe sperren · Ziehen: Ebenenreihenfolge"));
            }else item->setToolTip(tr("Audio wird aus dem globalen OBS-Audiomix übernommen; diese Zeile steuert keine Audioaufnahme."));
            item->setText(label(x));break;
        }
        list->viewport()->update();
    }
    void refreshLayerLabel(int row){refreshLayerLabelFor(active_,row);}
    void addSource(int mode,const clipcore::Input& input,const QJsonObject& saved={}){
        auto* c=canvases_[mode];auto* list=lists_[mode];
        auto& sel=selections_[mode];
        if(sel.selected(input.uuid))return;
        const auto uuid=QString::fromStdString(input.uuid);
        if(input.video&&!c->add(uuid))return;
        if(!sel.set(input.uuid,true)){if(input.video)c->remove(c->count()-1);return;}
        auto* item=new QListWidgetItem(label(input));
        item->setData(Qt::UserRole,uuid);
        item->setData(videoRole,input.video);
        item->setFlags((item->flags()|Qt::ItemIsDragEnabled)&~(Qt::ItemIsDropEnabled|Qt::ItemIsUserCheckable));
        const QSignalBlocker blocker(list);
        list->insertItem(0,item);
        if(input.video){
            const auto v=c->count()-1;
            const auto values=saved.value("transform").toArray();
            if(values.size()==8&&std::all_of(values.begin(),values.end(),[](const auto& val){return val.isDouble();})){
                clipcore::Transform t{{values[0].toDouble(),values[1].toDouble(),values[2].toDouble(),values[3].toDouble()},
                    {values[4].toDouble(),values[5].toDouble(),values[6].toDouble(),values[7].toDouble()},saved.value("stretch").toBool(false)};
                c->setTransform(v,t);
            }
            c->setLayerVisible(v,saved.value("visible").toBool(true));
            c->setLayerLocked(v,saved.value("locked").toBool(false));
        }
        refreshLayerLabelFor(mode,0);
        list->setCurrentRow(0);c->select(videoIndex(list,0));
    }
    void showAddPopup(){
        refresh();
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Quellen hinzufügen · %1").arg(active_==Shorts?tr("Shorts"):tr("Live")));
        dialog.resize(350,340);
        QVBoxLayout layout(&dialog);
        QLineEdit search(&dialog);search.setPlaceholderText(tr("Quellen suchen"));layout.addWidget(&search);
        QListWidget choices(&dialog);choices.setSelectionMode(QAbstractItemView::MultiSelection);
        choices.setToolTip(tr("Quellen anklicken – Mehrfachauswahl möglich."));layout.addWidget(&choices);
        const int mode=active_;
        for(const auto& x:selections_[mode].inputs()){
            if(selections_[mode].selected(x.uuid))continue;
            auto* item=new QListWidgetItem(label(x),&choices);
            item->setData(Qt::UserRole,QString::fromStdString(x.uuid));

        }
        connect(&search,&QLineEdit::textChanged,&dialog,[&](const QString& text){
            for(int i=0;i<choices.count();++i)choices.item(i)->setHidden(!choices.item(i)->text().contains(text,Qt::CaseInsensitive));
        });
        QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        buttons.button(QDialogButtonBox::Ok)->setText(tr("Hinzufügen"));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
        layout.addWidget(&buttons);
        connect(&choices,&QListWidget::itemSelectionChanged,&dialog,[&]{
            buttons.button(QDialogButtonBox::Ok)->setEnabled(!choices.selectedItems().isEmpty());
        });
        connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted||!ready_)return;
        for(int i=0;i<choices.count();++i){
            auto* item=choices.item(i);if(!item->isSelected())continue;
            auto id=item->data(Qt::UserRole).toString().toStdString();
            const auto& inputs=selections_[mode].inputs();
            auto it=std::find_if(inputs.begin(),inputs.end(),[&](const auto& x){return x.uuid==id;});
            if(it!=inputs.end())addSource(mode,*it);
        }
        updateTools();requestSave();
    }
    void syncOrder(int mode){
        auto* list=lists_[mode];auto* c=canvases_[mode];
        std::vector<QString> order;
        for(int i=list->count()-1;i>=0;--i)if(isVideo(list,i))order.push_back(list->item(i)->data(Qt::UserRole).toString());
        if(!c->reorder(order)){
            blog(LOG_WARNING,"[CaptureIQ] Ignoring invalid source order");
            return;
        }
        c->select(videoIndex(list,list->currentRow()));
        requestSave();
    }
    void switchLayout(int mode){
        if(mode<0||mode>1||mode==active_)return;
        canvas_->setPreview(false);
        active_=mode;canvas_=canvases_[mode];layers_=lists_[mode];
        listStack_->setCurrentWidget(layers_);
        applyResolution();syncPreview();updateTools();updateStatus();
    }
    void updateStatus(){
        if(!status_)return;
        status_->setText(tr("Live · Kamera: %1\nShorts · %2").arg(camera_.status(),outputs_.status(recordMode_==clipcore::OutputMode::Disabled,replayMode_==clipcore::OutputMode::Disabled)));
        updateTools();
    }
    void editTransform(const QString& uuid){
        const int row=rowForUuid(uuid),v=videoIndex(row);
        if(v<0||canvas_->layerLocked(v))return;
        const auto original=canvas_->transform(v);
        const auto size=canvas_->canvasSize();
        const double cw=size.width,ch=size.height;
        QDialog dialog(this);dialog.setWindowTitle(tr("Quelle bearbeiten"));
        QVBoxLayout layout(&dialog);
        QFormLayout form;layout.addLayout(&form);
        auto field=[&](const QString& name,double value,double low,double high,const QString& unit){
            auto* box=new QDoubleSpinBox(&dialog);box->setRange(low,high);box->setDecimals(2);
            box->setValue(value);box->setSuffix(unit);form.addRow(name,box);return box;
        };
        auto* x=field(tr("Position X"),original.rect.x*cw,-100*cw,100*cw," px");
        auto* y=field(tr("Position Y"),original.rect.y*ch,-100*ch,100*ch," px");
        auto* w=field(tr("Breite"),original.rect.w*cw,.001*cw,100*cw," px");
        auto* h=field(tr("Höhe"),original.rect.h*ch,.001*ch,100*ch," px");
        auto* left=field(tr("Zuschnitt links"),original.crop.left*100,0,95," %");
        auto* top=field(tr("Zuschnitt oben"),original.crop.top*100,0,95," %");
        auto* right=field(tr("Zuschnitt rechts"),original.crop.right*100,0,95," %");
        auto* bottom=field(tr("Zuschnitt unten"),original.crop.bottom*100,0,95," %");
        QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout.addWidget(&buttons);
        connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&]{
            clipcore::Transform t{{x->value()/cw,y->value()/ch,w->value()/cw,h->value()/ch},
                                  {left->value()/100,top->value()/100,right->value()/100,bottom->value()/100},
                                  original.stretch};
            if(std::abs(w->value()-original.rect.w*cw)>.011||std::abs(h->value()-original.rect.h*ch)>.011){
                if(std::abs(t.rect.w/t.rect.h-original.rect.w/original.rect.h)>.0001)t.stretch=true;
            }
            if(!clipcore::valid_transform(t)){
                QMessageBox::warning(&dialog,tr("Ungültiger Zuschnitt"),tr("Gegenüberliegende Zuschnitte dürfen zusammen höchstens 95 % betragen."));return;
            }
            const int current=videoIndex(rowForUuid(uuid));
            if(current>=0&&!canvas_->layerLocked(current)){canvas_->setTransform(current,t);requestSave();}
            dialog.accept();
        });
        dialog.exec();
    }
    void showLayerMenu(int row,const QPoint& global){
        if(row<0||row>=layers_->count())return;
        layers_->setCurrentRow(row);
        const auto uuid=layers_->item(row)->data(Qt::UserRole).toString();
        const int v=videoIndex(row);
        QMenu menu(this);
        QAction *left=nullptr,*right=nullptr,*upper=nullptr,*lower=nullptr,*hCenter=nullptr,*vCenter=nullptr;
        QAction *visible=nullptr,*locked=nullptr,*edit=nullptr,*center=nullptr,*fit=nullptr,*fill=nullptr,*reset=nullptr,*resetCrop=nullptr,*back=nullptr,*front=nullptr,*bottom=nullptr,*top=nullptr;
        if(v>=0){
            visible=menu.addAction(tr("Sichtbar"));visible->setCheckable(true);visible->setChecked(canvas_->layerVisible(v));
            locked=menu.addAction(tr("Position sperren"));locked->setCheckable(true);locked->setChecked(canvas_->layerLocked(v));
            menu.addSeparator();
            auto* transform=menu.addMenu(tr("Position & Größe"));transform->setEnabled(!canvas_->layerLocked(v));
            edit=transform->addAction(tr("Werte bearbeiten…"));
            center=transform->addAction(tr("Zentrieren"));
            auto* align=transform->addMenu(tr("Ausrichten"));
            left=align->addAction(tr("Linker Rand"));
            hCenter=align->addAction(tr("Horizontal zentrieren"));
            right=align->addAction(tr("Rechter Rand"));
            align->addSeparator();
            upper=align->addAction(tr("Oberer Rand"));
            vCenter=align->addAction(tr("Vertikal zentrieren"));
            lower=align->addAction(tr("Unterer Rand"));
            fit=transform->addAction(tr("In Leinwand einpassen"));
            fill=transform->addAction(tr("Leinwand ausfüllen"));
            resetCrop=transform->addAction(tr("Zuschnitt zurücksetzen"));
            reset=transform->addAction(tr("Transformation zurücksetzen"));
            auto* order=menu.addMenu(tr("Ebenenreihenfolge"));
            front=order->addAction(tr("Eine Ebene nach vorne"));front->setEnabled(v+1<canvas_->count());
            back=order->addAction(tr("Eine Ebene nach hinten"));back->setEnabled(v>0);
            top=order->addAction(tr("Ganz nach vorne"));top->setEnabled(v+1<canvas_->count());
            bottom=order->addAction(tr("Ganz nach hinten"));bottom->setEnabled(v>0);
            menu.addSeparator();
        }
        auto* remove=menu.addAction(tr("Aus CaptureIQ entfernen"));
        auto* chosen=menu.exec(global);
        if(!chosen)return;
        const int current=rowForUuid(uuid), index=videoIndex(current);
        if(current<0)return;
        if(chosen==remove){removeRow(current);updatePicker();requestSave();return;}
        if(index<0)return;
        if(chosen==visible){canvas_->setLayerVisible(index,visible->isChecked());refreshLayerLabel(current);requestSave();return;}
        if(chosen==locked){canvas_->setLayerLocked(index,locked->isChecked());refreshLayerLabel(current);requestSave();return;}
        if(chosen==front||chosen==back){moveRow(current,chosen==front?1:-1);return;}
        if(chosen==top||chosen==bottom){
            while(true){const int r=rowForUuid(uuid),i=videoIndex(r);
                if(i<0||(chosen==top?i+1>=canvas_->count():i<=0))break;
                moveRow(r,chosen==top?1:-1);
                if(rowForUuid(uuid)==r)break;}
            return;
        }
        if(canvas_->layerLocked(index))return;
        if(chosen==edit){editTransform(uuid);return;}
        auto t=canvas_->transform(index);
        if(chosen==center)t=clipcore::center_transform(t);
        else if(chosen==left||chosen==hCenter||chosen==right)t=clipcore::align_transform(t,chosen==left?0:chosen==right?2:1,-1);
        else if(chosen==upper||chosen==vCenter||chosen==lower)t=clipcore::align_transform(t,-1,chosen==upper?0:chosen==lower?2:1);
        else if(chosen==fit||chosen==fill)t=clipcore::fit_transform(t,canvas_->sourceAspect(index),chosen==fill);
        else if(chosen==resetCrop)t.crop={};
        else if(chosen==reset)t=clipcore::fit_transform({{0,0,1,1},{},false},canvas_->sourceAspect(index),false);
        else return;
        canvas_->setTransform(index,t);requestSave();
    }
    void updatePicker(){updateTools();}
public:
    ShortsDock() {
        loadExportSettings();
        if(char* gamePath=obs_module_config_path("game-profiles.json")){
            gameSettingsPath_=QString::fromUtf8(gamePath);bfree(gamePath);gameSettings_=captureiq::loadGameSettings(gameSettingsPath_);
        }
        analysisSource_=gameSettings_.source;analysisFps_=gameSettings_.fps;
        applyGameProfile(gameSettings_.automatic?clipcore::GameProfile::Unknown:gameSettings_.manual);
        outputs_.setAutomaticReels(exportSettings_.autoReels);outputs_.setContentDirectory(exportSettings_.directory);
        if(!exportConfigPath_.isEmpty())reelExporter_.loadQueue(QFileInfo(exportConfigPath_).absolutePath());
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(6,6,6,6);
        layout->setSpacing(6);
        tabs_=new QTabBar(this);
        tabs_->setExpanding(true);tabs_->setDrawBase(false);
        tabs_->addTab(tr("Shorts"));tabs_->addTab(tr("Live"));
        tabs_->setCurrentIndex(Shorts);
        layout->addWidget(tabs_);
        auto* header=new QHBoxLayout;
        format_=new CompactFormatLabel(this);
        format_->setCompactText(tr("1080 × 1920"),tr("9:16 · CaptureIQ %1").arg(QStringLiteral(CAPTUREIQ_VERSION)));
        header->addWidget(format_,1);
        preview_=new QToolButton(this);
        preview_->setCheckable(true);preview_->setAutoRaise(true);
        preview_->setIconSize(QSize(16,16));preview_->setToolButtonStyle(Qt::ToolButtonIconOnly);
        updatePreviewButton(false);
        header->addWidget(preview_);
        layout->addLayout(header);
        updateLink_=new QLabel(this);
        updateLink_->setText(QStringLiteral("<a href=\"update\">%1</a>").arg(tr("Update verfügbar, jetzt aktualisieren").toHtmlEscaped()));
        updateLink_->setTextFormat(Qt::RichText);
        updateLink_->setTextInteractionFlags(Qt::LinksAccessibleByMouse|Qt::LinksAccessibleByKeyboard);
        updateLink_->setOpenExternalLinks(false);
        updateLink_->setWordWrap(true);
        updateLink_->hide();
        layout->addWidget(updateLink_);
        connect(updateLink_,&QLabel::linkActivated,this,[this](const QString&){openUpdateInstaller();});
        updateResultTimer_=new QTimer(this);
        updateResultTimer_->setInterval(100);
        connect(updateResultTimer_,&QTimer::timeout,this,[this]{pollUpdateResult();});
        updateTimer_=new QTimer(this);
        updateTimer_->setInterval(30*60*1000);
        connect(updateTimer_,&QTimer::timeout,this,[this]{checkForUpdate();});
        updateTimer_->start();
        QTimer::singleShot(0,this,[this]{checkForUpdate();});
        auto* portrait=new PortraitHost(this);
        stack_=portrait->stack();
        auto* paused=new QLabel(tr("Vorschau pausiert"),stack_);
        paused->setAlignment(Qt::AlignCenter);
        paused->setStyleSheet("background: #17191d; color: #e0e0e0;");
        paused->setMinimumSize(1,1);
        paused->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        stack_->addWidget(paused);
        for(int mode=0;mode<2;++mode){
            canvases_[mode]=new VideoCanvas(stack_);
            stack_->addWidget(canvases_[mode]);
            canvases_[mode]->setToolTip(tr("Ziehen: verschieben · Griffe: skalieren · Option: zuschneiden · Shift: frei skalieren · Rechtsklick: bearbeiten"));
        }
        canvas_=canvases_[Shorts];applyResolution();stack_->setCurrentIndex(0);
        layout->addWidget(portrait,1);
        listStack_=new QStackedWidget(this);
        listStack_->setMinimumHeight(75);listStack_->setMaximumHeight(160);
        layout->addWidget(listStack_);
        for(int mode=0;mode<2;++mode){
            auto* list=new captureiq::SourceList(listStack_);
            lists_[mode]=list;listStack_->addWidget(list);
            auto* c=canvases_[mode];
            list->setToolTip(tr("Obere Quellen liegen vor unteren. Ziehen zum Anordnen. Doppelklick: Position & Größe."));
            list->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(list,&QListWidget::itemDoubleClicked,this,[this,mode](QListWidgetItem* item){
                if(active_==mode)editTransform(item->data(Qt::UserRole).toString());
            });
            connect(list,&QListWidget::customContextMenuRequested,this,[this,mode,list](const QPoint& pos){
                if(active_==mode)if(auto* item=list->itemAt(pos))showLayerMenu(list->row(item),list->viewport()->mapToGlobal(pos));
            });
            list->toggle=[this,mode,c,list](int row,bool lock){
                const int v=videoIndex(list,row);if(v<0)return;
                if(lock)c->setLayerLocked(v,!c->layerLocked(v));else c->setLayerVisible(v,!c->layerVisible(v));
                c->update();refreshLayerLabelFor(mode,row);requestSave();
            };
            list->reordered=[this,mode]{syncOrder(mode);};
            connect(list,&QListWidget::currentRowChanged,this,[this,c,list](int row){c->select(videoIndex(list,row));});
            c->setContextHandler([this,mode](int i,QPoint pos){if(active_==mode)showLayerMenu(rowForVideo(i),pos);});
            c->setSelectionHandler([this,mode,list](int i){if(active_==mode)list->setCurrentRow(rowForVideo(i));});
            c->setChangedHandler([this]{requestSave();});
        }
        layers_=lists_[Shorts];
        // Reuse OBS's actual toolbar and icon theme, not a text "+" in a
        // fixed-width push button (OBS's padding can completely clip it).
        auto* sourceTools=new QToolBar(this);
        sourceTools->setMovable(false);sourceTools->setFloatable(false);
        sourceTools->setIconSize(QSize(16,16));
        sourceTools->setToolButtonStyle(Qt::ToolButtonIconOnly);
        sourceTools->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
        add_=new QToolButton(sourceTools);
        add_->setProperty("class",QStringLiteral("icon-plus"));
        QIcon plus(QStringLiteral(":/res/images/plus.svg"));
        if(plus.isNull()){
            // Safe vector-like fallback for OBS builds without the resource.
            QPixmap pixels(64,64);pixels.fill(Qt::transparent);
            QPainter painter(&pixels);painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(add_->palette().color(QPalette::ButtonText),6,Qt::SolidLine,Qt::RoundCap));
            painter.drawLine(18,32,46,32);painter.drawLine(32,18,32,46);
            painter.end();plus=QIcon(pixels);
        }
        add_->setIcon(plus);
        add_->setIconSize(QSize(16,16));
        add_->setToolButtonStyle(Qt::ToolButtonIconOnly);
        add_->setAutoRaise(true);
        add_->setToolTip(tr("Quellen hinzufügen"));
        add_->setAccessibleName(tr("Quellen hinzufügen"));
        sourceTools->addWidget(add_);
        cameraButton_=new QToolButton(sourceTools);
        cameraButton_->setAutoRaise(true);cameraButton_->setCheckable(true);
        cameraButton_->setAccessibleName(tr("Virtuelle Kamera (Live)"));
        auto* mainWindow=static_cast<QWidget*>(obs_frontend_get_main_window());
        auto cameraIcon=mainWindow->property("cameraIcon").value<QIcon>();
        if(cameraIcon.isNull())cameraIcon=QIcon(QStringLiteral(":/res/images/sources/camera.svg"));
        if(cameraIcon.isNull()){
            cameraButton_->setText(tr("Kamera"));cameraButton_->setToolButtonStyle(Qt::ToolButtonTextOnly);
        }else{
            cameraButton_->setIcon(cameraIcon);cameraButton_->setIconSize(QSize(16,16));
            cameraButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
        }
        sourceTools->addWidget(cameraButton_);
        connect(cameraButton_,&QToolButton::clicked,this,[this]{
            if(camera_.busy())camera_.stop();
            else{
                applyResolutionFor(Live);
                if(!camera_.start(canvases_[Live]->snapshot(),requestedRate(Live)))
                    QMessageBox::warning(this,tr("Virtuelle Kamera"),camera_.error());
            }
            syncOutputs();
            if(camera_.busy())outputTimer_->start();
        });
        settingsButton_=new QToolButton(sourceTools);
        settingsButton_->setAutoRaise(true);settingsButton_->setToolTip(tr("CaptureIQ-Einstellungen"));
        settingsButton_->setAccessibleName(tr("CaptureIQ-Einstellungen"));
        auto settingsIcon=mainWindow->property("settingsIcon").value<QIcon>();
        if(settingsIcon.isNull())settingsIcon=QIcon(QStringLiteral(":/res/images/settings.svg"));
        if(settingsIcon.isNull()){
            QPixmap pixels(64,64);pixels.fill(Qt::transparent);
            QPainter painter(&pixels);painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(32,32);painter.setPen(Qt::NoPen);
            painter.setBrush(settingsButton_->palette().color(QPalette::ButtonText));
            for(int i=0;i<8;++i){painter.drawRoundedRect(QRectF(-6,-29,12,16),2,2);painter.rotate(45);}
            painter.drawEllipse(QRectF(-21,-21,42,42));
            painter.setCompositionMode(QPainter::CompositionMode_Clear);painter.drawEllipse(QRectF(-9,-9,18,18));
            painter.end();settingsIcon=QIcon(pixels);
        }
        settingsButton_->setIcon(settingsIcon);settingsButton_->setIconSize(QSize(16,16));settingsButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
        sourceTools->addWidget(settingsButton_);
        connect(settingsButton_,&QToolButton::clicked,this,[this]{showSettings();});
        auto* contentButton=new QToolButton(sourceTools);
        contentButton->setAutoRaise(true);
        QPixmap folderPixels(64,64);folderPixels.fill(Qt::transparent);
        {QPainter painter(&folderPixels);painter.setRenderHint(QPainter::Antialiasing);
         const auto color=palette().color(QPalette::ButtonText);
         painter.setPen(QPen(color,5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));painter.setBrush(Qt::NoBrush);
         QPainterPath folder;folder.moveTo(6,16);folder.lineTo(24,16);folder.lineTo(30,23);folder.lineTo(57,23);folder.lineTo(57,51);folder.lineTo(6,51);folder.closeSubpath();painter.drawPath(folder);}
        contentButton->setIcon(QIcon(folderPixels));contentButton->setIconSize(QSize(16,16));
        contentButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
        contentButton->setToolTip(tr("Content-Ordner öffnen"));contentButton->setAccessibleName(tr("Content-Ordner öffnen"));
        connect(contentButton,&QToolButton::clicked,this,[this]{openContentDirectory(exportSettings_.directory,true);});
        sourceTools->addWidget(contentButton);
        layout->addWidget(sourceTools);
        manualRow_=new QWidget(this);
        auto* manualLayout=new QHBoxLayout(manualRow_);manualLayout->setContentsMargins(0,0,0,0);manualLayout->setSpacing(4);
        auto manualButton=[&](const QString& text){
            auto* button=new QToolButton(manualRow_);button->setText(text);
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);button->setAutoRaise(true);
            manualLayout->addWidget(button);return button;
        };
        recordManual_=manualButton(tr("Aufnahme starten"));
        replayManual_=manualButton(tr("Replay starten"));
        saveManualReplay_=manualButton(tr("Replay speichern"));
        manualLayout->addStretch();
        layout->addWidget(manualRow_);manualRow_->hide();
        connect(recordManual_,&QToolButton::clicked,this,[this]{
            if(!ready_||!frontendReady_||!clipcore::manual_controls(recordMode_))return;
            if(outputs_.recording())outputs_.stopRecording();
            else{
                applyResolutionFor(Shorts);
                if(!outputs_.startManualRecording(canvases_[Shorts]->snapshot(),requestedRate(Shorts)))
                    QMessageBox::warning(this,tr("Manuelle Aufnahme"),outputs_.recordingError());
            }
            syncOutputs();if(outputs_.busy()||camera_.busy())outputTimer_->start();
        });
        connect(replayManual_,&QToolButton::clicked,this,[this]{
            if(!ready_||!frontendReady_||!clipcore::manual_controls(replayMode_))return;
            if(outputs_.replaying())outputs_.stopReplay();
            else{
                applyResolutionFor(Shorts);
                if(!outputs_.startManualReplay(canvases_[Shorts]->snapshot(),requestedRate(Shorts)))
                    QMessageBox::warning(this,tr("Manueller Replay-Puffer"),outputs_.replayError());
            }
            syncOutputs();if(outputs_.busy()||camera_.busy())outputTimer_->start();
        });
        connect(saveManualReplay_,&QToolButton::clicked,this,[this]{
            if(frontendReady_&&clipcore::manual_controls(replayMode_))requestReplaySave();
            updateStatus();
        });
        connect(add_,&QToolButton::clicked,this,[this]{showAddPopup();});
        connect(tabs_,&QTabBar::currentChanged,this,[this](int mode){switchLayout(mode);});
        status_=new QLabel(tr("Aufnahme: Inaktiv · Replay: Inaktiv"),this);
        status_->setWordWrap(true);status_->setToolTip(tr("Aufnahme und Replay können automatisch, manuell oder deaktiviert sein. Audio stammt aus den OBS-Aufnahmespuren."));layout->addWidget(status_);
        connect(preview_,&QToolButton::toggled,this,[this](bool on){
            updatePreviewButton(on);syncPreview();
        });
        timer_=new QTimer(this);timer_->setInterval(1500);
        connect(timer_,&QTimer::timeout,this,[this]{refresh();});
        analysisStatus_=new QLabel(this);analysisStatus_->setWordWrap(true);analysisStatus_->hide();
        layout->addWidget(analysisStatus_);
        analysisTimer_=new QTimer(this);analysisTimer_->setInterval(500);
        connect(analysisTimer_,&QTimer::timeout,this,[this]{pollAnalysis();});
        reelStatus_=new QLabel(this);reelStatus_->setWordWrap(true);reelStatus_->hide();layout->addWidget(reelStatus_);
        reelExporter_.completed=[this](bool success){
            reelMessage(reelExporter_.status());
            if(!success)blog(LOG_WARNING,"[CaptureIQ Export] %s: %s",reelExporter_.status().toUtf8().constData(),reelExporter_.errorDetails().toUtf8().constData());
        };
        reelTimer_=new QTimer(this);reelTimer_->setInterval(1000);
        connect(reelTimer_,&QTimer::timeout,this,[this]{if(exportSettings_.autoReels&&analysisRunning_&&outputs_.replaying())requestReplaySave(true);pumpReels();});reelTimer_->start();
        outputTimer_=new QTimer(this);outputTimer_->setInterval(100);
        connect(outputTimer_,&QTimer::timeout,this,[this]{syncOutputs();});
        updateTools();
    }
    void moveRow(int row,int delta){
        const int from=videoIndex(row),to=from+delta;
        const int target=rowForVideo(to);
        if(from<0||target<0||!canvas_->moveLayer(from,to))return;
        const QSignalBlocker blocker(layers_);
        auto* item=layers_->takeItem(row);
        layers_->insertItem(target,item);
        layers_->setCurrentRow(target);
        canvas_->select(to);
        updateTools();
        requestSave();
    }
    void removeRowFor(int mode,int row){
        auto* list=lists_[mode];auto* c=canvases_[mode];
        if(row<0||row>=list->count())return;
        const int v=videoIndex(list,row);
        selections_[mode].set(list->item(row)->data(Qt::UserRole).toString().toStdString(),false);
        if(v>=0)c->remove(v);
        delete list->takeItem(row);
        c->select(videoIndex(list,list->currentRow()));
    }
    void removeRow(int row){removeRowFor(active_,row);updateTools();}
    void refresh(){
        applyResolution();
        std::vector<clipcore::Input> inputs;
        obs_enum_sources(collect,&inputs);
        for(int mode=0;mode<2;++mode){
            if(selections_[mode].update(inputs)){
                auto* list=lists_[mode];
                for(int i=list->count()-1;i>=0;--i){
                    const auto id=list->item(i)->data(Qt::UserRole).toString().toStdString();
                    if(!selections_[mode].selected(id)){removeRowFor(mode,i);continue;}
                    refreshLayerLabelFor(mode,i);
                }
            }
        }
        updateTools();updateStatus();
    }
    void requestSave(){
        if(outputs_.busy())outputs_.tick(canvases_[Shorts]->snapshot());
        if(camera_.busy())camera_.tick(canvases_[Live]->snapshot());
        if(ready_)obs_frontend_save();
    }
    QString serialize(int mode){
        QJsonArray rows;
        auto* list=lists_[mode];auto* c=canvases_[mode];
        // Back-to-front on disk preserves the v0.8 Shorts format exactly.
        for(int i=list->count()-1;i>=0;--i){
            QJsonObject row;
            row["uuid"]=list->item(i)->data(Qt::UserRole).toString();
            const int v=videoIndex(list,i);
            if(v>=0){
                const auto t=c->transform(v);auto r=t.rect;auto crop=t.crop;
                row["transform"]=QJsonArray{r.x,r.y,r.w,r.h,crop.left,crop.top,crop.right,crop.bottom};
                row["stretch"]=t.stretch;
                row["visible"]=c->layerVisible(v);
                row["locked"]=c->layerLocked(v);
            }
            rows.append(row);
        }
        return QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact));
    }
    void saveLayout(obs_data_t* data){
        if(!ready_&&!pending_)return;
        obs_data_set_int(data,"captureiq_record_mode",int(recordMode_));
        obs_data_set_int(data,"captureiq_replay_mode",int(replayMode_));
        for(int mode=0;mode<2;++mode){
            const auto json=ready_?serialize(mode):savedJson_[mode];
            obs_data_set_string(data,layoutKeys[mode],json.toUtf8().constData());
            obs_data_set_int(data,resolutionKeys[mode],resolutionModes_[mode]);
            obs_data_set_int(data,widthKeys[mode],manualWidths_[mode]);
            obs_data_set_int(data,fpsNumKeys[mode],customFps_[mode].num);
            obs_data_set_int(data,fpsDenKeys[mode],customFps_[mode].den);
        }
    }
    void clearLayout(){
        preview_->setChecked(false);
        for(int mode=0;mode<2;++mode){
            canvases_[mode]->setPreview(false);canvases_[mode]->clear();lists_[mode]->clear();
            selections_[mode]=clipcore::SourceSelection{};
        }
        updateTools();
    }
    void queueLayout(obs_data_t* data){
        ++collectionRevision_;
        ready_=false;pending_=true;
        recordMode_=clipcore::output_mode(int(obs_data_get_int(data,"captureiq_record_mode")));
        replayMode_=clipcore::output_mode(int(obs_data_get_int(data,"captureiq_replay_mode")));
        for(int mode=0;mode<2;++mode){
            savedJson_[mode]=QString::fromUtf8(obs_data_get_string(data,layoutKeys[mode]));
            const auto resolution=obs_data_get_int(data,resolutionKeys[mode]);
            resolutionModes_[mode]=obs_data_has_user_value(data,resolutionKeys[mode])&&resolution>=Recording&&resolution<=Manual?
                static_cast<ResolutionMode>(resolution):Recording;
            const auto width=obs_data_get_int(data,widthKeys[mode]);
            manualWidths_[mode]=width>=180&&width<=4320?clipcore::portrait_resolution(uint32_t(width),uint32_t(width)).width:1080;
            const auto num=obs_data_get_int(data,fpsNumKeys[mode]),den=obs_data_get_int(data,fpsDenKeys[mode]);
            customFps_[mode]=num>0&&num<=UINT32_MAX&&den>0&&den<=UINT32_MAX?clipcore::reduced({uint32_t(num),uint32_t(den)}):clipcore::FrameRate{};
        }
        QTimer::singleShot(0,this,[this]{finishCollection();});
    }
    void finishCollection(){
        if(ready_)return;
        if(!pending_){ready_=true;refresh();syncExistingOutputs();return;}
        clearLayout();refresh();
        for(int mode=0;mode<2;++mode){
            QJsonParseError error{};
            const auto doc=QJsonDocument::fromJson(savedJson_[mode].toUtf8(),&error);
            if(error.error!=QJsonParseError::NoError||!doc.isArray())continue;
            for(const auto& value:doc.array()){
                if(!value.isObject())continue;
                const auto row=value.toObject();
                const auto uuid=row.value("uuid").toString().toStdString();
                if(uuid.empty())continue;
                const auto& inputs=selections_[mode].inputs();
                auto it=std::find_if(inputs.begin(),inputs.end(),[&](const auto& x){return x.uuid==uuid;});
                if(it!=inputs.end())addSource(mode,*it,row);
            }
        }
        pending_=false;ready_=true;updateTools();syncExistingOutputs();
    }
    void pauseForCollection(){
        stopAnalysis();++collectionRevision_;
        outputTimer_->stop();camera_.shutdown();outputs_.shutdown();
        if(ready_){
            for(int mode=0;mode<2;++mode)savedJson_[mode]=serialize(mode);
            pending_=true;ready_=false;
        }
        clearLayout();
    }
    void resetCollection(){
        ready_=false;pending_=false;savedJson_={};clearLayout();
        resolutionModes_={Recording,Recording};manualWidths_={1080,1080};customFps_={};recordMode_=replayMode_=clipcore::OutputMode::Automatic;applyResolution();
    }
    void bindDockVisibility() {
        // QDockWidget::visibilityChanged also fires when a tabified dock is
        // selected/deselected, unlike QWidget::isVisible() on all platforms.
        for(auto* parent=parentWidget();parent;parent=parent->parentWidget()){
            if(auto* container=qobject_cast<QDockWidget*>(parent)){
                dockTabActive_=container->isVisible();
                connect(container,&QDockWidget::visibilityChanged,this,[this](bool visible){
                    dockTabActive_=visible;
                    if(!visible){canvas_->setPreview(false);stack_->setCurrentIndex(0);}
                    else QTimer::singleShot(0,this,[this]{syncPreview();});
                });
                break;
            }
        }
        syncPreview();
    }
    void frontendFinishedLoading(){
        frontendLoaded_=true;frontendReady_=true;
        if(ready_)syncExistingOutputs();else finishCollection();
        updateTools();
    }
    void syncExistingOutputs(){
        if(!ready_||!frontendReady_)return;
        if(clipcore::follows_obs(recordMode_)&&obs_frontend_recording_active()&&!outputs_.recording())outputEvent(OBS_FRONTEND_EVENT_RECORDING_STARTED);
        if(clipcore::follows_obs(replayMode_)&&obs_frontend_replay_buffer_active()&&!outputs_.replaying())outputEvent(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
    }
    void syncOutputs(){
        camera_.tick(canvases_[Live]->snapshot());
        outputs_.tick(canvases_[Shorts]->snapshot());
        collectSavedReels();
        if(outputs_.takeSaveRequest()&&!exportSettings_.autoReels)requestReplaySave();
        updateStatus();
        if(!outputs_.busy()&&!camera_.busy()){outputTimer_->stop();applyResolution();}
    }
    void outputEvent(obs_frontend_event event){
        switch(event){
        case OBS_FRONTEND_EVENT_RECORDING_STARTED:
            if(ready_&&frontendReady_&&clipcore::follows_obs(recordMode_)&&!outputs_.recording()){applyResolution();outputs_.startRecording(canvases_[Shorts]->snapshot(),requestedRate(Shorts));}
            break;
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
            if(ready_&&frontendReady_&&clipcore::follows_obs(replayMode_)&&!outputs_.replaying()){applyResolution();outputs_.startReplay(canvases_[Shorts]->snapshot(),requestedRate(Shorts));}
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STOPPING:
        case OBS_FRONTEND_EVENT_RECORDING_STOPPED: if(clipcore::follows_obs(recordMode_))outputs_.stopRecording();break;
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPING:
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED: if(clipcore::follows_obs(replayMode_))outputs_.stopReplay();break;
        case OBS_FRONTEND_EVENT_RECORDING_PAUSED: if(clipcore::follows_obs(recordMode_))outputs_.pauseRecording(true);break;
        case OBS_FRONTEND_EVENT_RECORDING_UNPAUSED: if(clipcore::follows_obs(recordMode_))outputs_.pauseRecording(false);break;
        case OBS_FRONTEND_EVENT_PROFILE_CHANGING: stopAnalysis();++collectionRevision_;frontendReady_=false;camera_.shutdown();outputs_.shutdown();break;
        case OBS_FRONTEND_EVENT_PROFILE_CHANGED: frontendReady_=frontendLoaded_;syncExistingOutputs();break;
        default:return;
        }
        syncOutputs();
        if(outputs_.busy()||camera_.busy())outputTimer_->start();
    }
    ~ShortsDock() override{stopAnalysis();camera_.shutdown();outputs_.shutdown();stopUpdateCheck();}
    void shutdown(){stopAnalysis();timer_->stop();outputTimer_->stop();if(reelTimer_)reelTimer_->stop();camera_.shutdown();outputs_.shutdown();stopUpdateCheck();for(auto* c:canvases_)c->shutdown();}
protected:
    void showEvent(QShowEvent* e) override{
        QWidget::showEvent(e);refresh();timer_->start();
        QTimer::singleShot(0,this,[this]{syncPreview();});
    }
    void hideEvent(QHideEvent* e) override{
        timer_->stop();canvas_->setPreview(false);stack_->setCurrentIndex(0);
        QWidget::hideEvent(e);
    }
};
QPointer<ShortsDock> dock;
bool added=false;
void removeDock() {
    if(!added) return;
    added=false;
    if(dock)dock->shutdown();
    // The frontend owns the embedded QWidget after successful registration.
    obs_frontend_remove_dock(dockId);
    dock=nullptr;
}
void frontendEvent(enum obs_frontend_event event,void*) {
    if(event==OBS_FRONTEND_EVENT_EXIT) removeDock();
    else if(event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING && dock)dock->pauseForCollection();
    else if(event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP && dock)dock->resetCollection();
    else if(event==OBS_FRONTEND_EVENT_FINISHED_LOADING&&dock)dock->frontendFinishedLoading();
    else if(event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED&&dock)dock->finishCollection();
    else if(dock)dock->outputEvent(event);
}
void collectionSave(obs_data_t* data,bool saving,void*){
    if(!dock||!data)return;
    if(saving)dock->saveLayout(data);
    else dock->queueLayout(data);
}
}
bool obs_module_load(void) {
    if(!obs_frontend_get_main_window()) return false;
    curlReady=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
    if(!curlReady)blog(LOG_WARNING,"[CaptureIQ Shorts] Could not initialize system libcurl");
    blog(LOG_INFO,"[CaptureIQ Shorts] Loaded %s Build %d.%d",CAPTUREIQ_VERSION,CAPTUREIQ_BUILD,CAPTUREIQ_BUILD_ATTEMPT);
    captureiq::PortraitComposition::registerType();
    captureiq::LiveCamera::registerType();
    dock=new ShortsDock;
    if(!obs_frontend_add_dock_by_id(dockId,"CaptureIQ Shorts",dock.data())) {
        delete dock.data();
        dock=nullptr;
        if(curlReady){curl_global_cleanup();curlReady=false;}
        return false;
    }
    added=true;
    dock->bindDockVisibility();
    obs_frontend_add_event_callback(frontendEvent,nullptr);
    obs_frontend_add_save_callback(collectionSave,nullptr);
    return true;
}
void obs_module_unload(void) {
    obs_frontend_remove_save_callback(collectionSave,nullptr);
    obs_frontend_remove_event_callback(frontendEvent,nullptr);
    removeDock();
    if(curlReady){curl_global_cleanup();curlReady=false;}
}

