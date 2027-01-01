#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QListWidget>
#include <QStackedWidget>
#include "video_canvas.hpp"
#include "coupled_output.hpp"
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
#include <QInputDialog>
#include <util/config-file.h>
#include <QMessageBox>
#ifndef CAPTUREIQ_BUILD
#define CAPTUREIQ_BUILD 0
#endif
#ifndef CAPTUREIQ_BUILD_ATTEMPT
#define CAPTUREIQ_BUILD_ATTEMPT 0
#endif
#ifndef CAPTUREIQ_VERSION
#define CAPTUREIQ_VERSION "0.8.0-dev"
#endif
#include "../src/source_selection.hpp"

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
class ShortsDock final : public QWidget {
    clipcore::SourceSelection selection_;
    VideoCanvas* canvas_;
    captureiq::CoupledOutput outputs_;
    QTimer* outputTimer_{};
    QStackedWidget* stack_;
    QComboBox* available_;
    QListWidget* layers_;
    QPushButton* preview_;
    QPushButton* add_;
    bool ready_{};
    bool pending_{};
    QString savedJson_;
    static constexpr const char* layoutKey="captureiq_shorts_layout_v1";
    static constexpr const char* resolutionKey="captureiq_shorts_resolution_mode";
    static constexpr const char* widthKey="captureiq_shorts_resolution_width";
    enum ResolutionMode { Recording=0,Base=1,Manual=2 };
    ResolutionMode resolutionMode_{Recording};
    int manualWidth_{1080};
    QToolButton* format_{};
    QLabel* status_;
    QTimer* timer_;
    QLabel* updateLink_{};
    QTimer* updateTimer_{};
    QTimer* updateResultTimer_{};
    std::atomic_bool updateCancelled_{false};
    bool updateStopping_{};
    std::future<captureiq::UpdateHttpResult> updateFuture_;
    QString updateTag_;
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
    void applyResolution(){
        if(!format_||!canvas_||outputs_.busy())return;
        auto size=canvas_->canvasSize();
        if(resolutionMode_==Manual)size=clipcore::portrait_resolution(manualWidth_,manualWidth_);
        else{
            obs_video_info video{};
            if(obs_get_video_info(&video))
                size=resolutionMode_==Base?clipcore::portrait_resolution(video.base_width,video.base_height):recordingSize(video);
        }
        canvas_->setCanvasSize(size);
        const auto label=tr("9:16 · %1 × %2").arg(size.width).arg(size.height);
        if(format_->text()!=label)format_->setText(label);
    }
    void setResolution(ResolutionMode mode,int width=1080){
        resolutionMode_=mode;
        if(mode==Manual)manualWidth_=clipcore::portrait_resolution(width,width).width;
        applyResolution();requestSave();
    }
    void populateResolutionMenu(QMenu* menu){
        menu->clear();
        auto add=[&](const QString& name,ResolutionMode mode,int width=1080){
            auto* action=menu->addAction(name);
            action->setCheckable(true);
            action->setChecked(resolutionMode_==mode&&(mode!=Manual||manualWidth_==width));
            connect(action,&QAction::triggered,this,[this,mode,width]{setResolution(mode,width);});
        };
        add(tr("OBS-Aufnahme übernehmen (automatisch)"),Recording);
        add(tr("OBS-Basisleinwand übernehmen (automatisch)"),Base);
        menu->addSeparator();
        for(const int width:{720,1080,1440,2160})
            add(tr("%1 × %2").arg(width).arg(width/9*16),Manual,width);
        auto* custom=menu->addAction(tr("Eigene Auflösung…"));
        custom->setCheckable(true);
        custom->setChecked(resolutionMode_==Manual&&manualWidth_!=720&&manualWidth_!=1080&&manualWidth_!=1440&&manualWidth_!=2160);
        connect(custom,&QAction::triggered,this,[this]{
            bool ok=false;
            const int w=QInputDialog::getInt(this,tr("Eigene Hochformat-Auflösung"),
                tr("Breite in Pixeln (9:16; nächstes Vielfaches von 18):"),canvas_->canvasSize().width,180,4320,18,&ok);
            if(ok)setResolution(Manual,w);
        });
    }
    void syncPreview() {
        const bool active=preview_->isChecked() && dockTabActive_ && isVisible();
        if(active){stack_->setCurrentIndex(1);canvas_->setPreview(true);}
        else{canvas_->setPreview(false);stack_->setCurrentIndex(0);}
    }
    void checkForUpdate() {
        if(updateStopping_||!curlReady||updateFuture_.valid())return;
        updateCancelled_=false;
        try{
            updateFuture_=std::async(std::launch::async,[this]{return captureiq::fetchReleases(updateCancelled_);});
            updateResultTimer_->start();
        }catch(const std::exception& e){blog(LOG_WARNING,"[CaptureIQ Shorts] Update worker could not start: %s",e.what());updateTimer_->start(120000);}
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
            return;
        }
        QJsonParseError error{};
        const auto doc=QJsonDocument::fromJson(QByteArray::fromStdString(result.body),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isArray()){
            blog(LOG_WARNING,"[CaptureIQ Shorts] Invalid GitHub release response");
            updateTimer_->start(120000);return;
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
    static constexpr int videoRole=Qt::UserRole+1;
    bool isVideo(int row) const {
        return row>=0 && row<layers_->count() && layers_->item(row)->data(videoRole).toBool();
    }
    int videoIndex(int row) const {
        if(!isVideo(row))return -1;
        int n=0;
        for(int i=0;i<row;++i)if(isVideo(i))++n;
        return n;
    }
    int rowForVideo(int index) const {
        if(index<0)return -1;
        for(int i=0;i<layers_->count();++i)if(isVideo(i)&&index--==0)return i;
        return -1;
    }
    QString label(const clipcore::Input& x) const {
        auto name=QString::fromStdString(x.name);
        if(x.kind=="group")name+=tr(" (Gruppe)");
        else if(!x.video)name+=tr(" (Audio)");
        return name;
    }
    void updateTools(){add_->setEnabled(available_->currentIndex()>=0);}
    int rowForUuid(const QString& uuid)const{
        for(int i=0;i<layers_->count();++i)if(layers_->item(i)->data(Qt::UserRole).toString()==uuid)return i;
        return -1;
    }
    void refreshLayerLabel(int row){
        if(row<0||row>=layers_->count())return;
        const QSignalBlocker blocker(layers_);
        auto* item=layers_->item(row);
        const auto id=item->data(Qt::UserRole).toString().toStdString();
        for(const auto& x:selection_.inputs())if(x.uuid==id){
            auto name=label(x);const int v=videoIndex(row);
            if(v>=0){
                item->setFlags(item->flags()|Qt::ItemIsUserCheckable);
                item->setCheckState(canvas_->layerVisible(v)?Qt::Checked:Qt::Unchecked);
                item->setToolTip(tr("Sichtbarkeit umschalten · Doppelklick: Position & Größe"));
                if(canvas_->layerLocked(v))name+=tr(" · gesperrt");
            }
            item->setText(name);break;
        }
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
    void updatePicker(){
        const QString previous=available_->currentData().toString();
        QSignalBlocker blocker(available_);
        available_->clear();
        for(const auto& x:selection_.inputs()){
            if(selection_.selected(x.uuid))continue;
            available_->addItem(label(x),QString::fromStdString(x.uuid));
            available_->setItemData(available_->count()-1,x.video,videoRole);
        }
        const int index=available_->findData(previous);
        if(index>=0)available_->setCurrentIndex(index);
        updateTools();
    }
public:
    ShortsDock() {
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(6,6,6,6);
        layout->setSpacing(6);
        auto* header=new QHBoxLayout;
        format_=new QToolButton(this);
        format_->setText(tr("9:16 · 1080 × 1920"));
        format_->setToolTip(tr("CaptureIQ Shorts %1 (Build %2.%3) · Auflösung wählen · Rechtsklick: Updates prüfen").arg(QStringLiteral(CAPTUREIQ_VERSION)).arg(CAPTUREIQ_BUILD).arg(CAPTUREIQ_BUILD_ATTEMPT));
        auto* resolutionMenu=new QMenu(format_);
        connect(resolutionMenu,&QMenu::aboutToShow,this,[this,resolutionMenu]{populateResolutionMenu(resolutionMenu);});
        format_->setMenu(resolutionMenu);
        format_->setPopupMode(QToolButton::InstantPopup);
        format_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(format_,&QToolButton::customContextMenuRequested,this,[this](const QPoint& pos){
            QMenu menu(this);auto* check=menu.addAction(tr("Nach Updates suchen"));
            if(menu.exec(format_->mapToGlobal(pos))==check)checkForUpdate();
        });
        header->addWidget(format_);
        header->addStretch();
        preview_=new QPushButton(tr("Vorschau starten"),this);
        preview_->setCheckable(true);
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
        connect(updateLink_,&QLabel::linkActivated,this,[this](const QString&){
            if(updateTag_.isEmpty())return;
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/kreizi94/CaptureIQ/releases/download/%1/CaptureIQ-Shorts-macOS-arm64.pkg").arg(updateTag_)));
        });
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
        canvas_=new VideoCanvas(stack_);
        stack_->addWidget(canvas_);
        applyResolution();
        stack_->setCurrentIndex(0);
        layout->addWidget(portrait,1);
        auto* addRow=new QHBoxLayout;
        available_=new QComboBox(this);
        available_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        available_->setMinimumContentsLength(8);
        available_->setPlaceholderText(tr("Quelle hinzufügen"));
        add_=new QPushButton(tr("Hinzufügen"),this);
        addRow->addWidget(available_,1);addRow->addWidget(add_);
        layout->addLayout(addRow);
        layers_=new QListWidget(this);
        layers_->setMaximumHeight(100);
        layers_->setMinimumHeight(55);
        layout->addWidget(layers_);
        canvas_->setToolTip(tr("Ziehen: verschieben & einrasten · Cmd: ohne Einrasten · Griffe: skalieren · Option: zuschneiden · Shift: frei skalieren · Pfeiltasten: 1 px, Shift: 10 px · Rechtsklick: bearbeiten"));
        layers_->setToolTip(tr("Untere Einträge liegen vor oberen · Doppelklick: Position & Größe"));
        connect(layers_,&QListWidget::itemChanged,this,[this](QListWidgetItem* item){
            const int v=videoIndex(layers_->row(item));
            if(v<0)return;
            const bool visible=item->checkState()==Qt::Checked;
            if(canvas_->layerVisible(v)!=visible){canvas_->setLayerVisible(v,visible);requestSave();}
        });
        connect(layers_,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){
            editTransform(item->data(Qt::UserRole).toString());
        });
        layers_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(layers_,&QListWidget::customContextMenuRequested,this,[this](const QPoint& pos){
            if(auto* item=layers_->itemAt(pos))showLayerMenu(layers_->row(item),layers_->viewport()->mapToGlobal(pos));
        });
        canvas_->setContextHandler([this](int i,QPoint pos){showLayerMenu(rowForVideo(i),pos);});
        status_=new QLabel(tr("Aufnahme: Inaktiv · Replay: Inaktiv"),this);
        status_->setWordWrap(true);status_->setToolTip(tr("Aufnahme und Replay folgen OBS automatisch. Audio stammt aus den globalen OBS-Aufnahmespuren. Dateien: Unterordner CaptureIQ Shorts."));layout->addWidget(status_);
        connect(preview_,&QPushButton::toggled,this,[this](bool on){
            syncPreview();
            preview_->setText(on?tr("Vorschau pausieren"):tr("Vorschau starten"));
        });
        connect(add_,&QPushButton::clicked,this,[this]{
            const auto id=available_->currentData().toString();
            const bool video=available_->currentData(videoRole).toBool();
            if(id.isEmpty()||selection_.selected(id.toStdString()))return;
            if(video&&!canvas_->add(id))return;
            if(!selection_.set(id.toStdString(),true)){
                if(video)canvas_->remove(canvas_->count()-1);
                return;
            }
            auto* item=new QListWidgetItem(available_->currentText(),layers_);
            {
                const QSignalBlocker blocker(layers_);
                item->setData(Qt::UserRole,id);
                item->setData(videoRole,video);
                refreshLayerLabel(layers_->count()-1);
            }
            layers_->setCurrentRow(layers_->count()-1);
            updatePicker();
            requestSave();
        });
        canvas_->setChangedHandler([this]{requestSave();});
        connect(layers_,&QListWidget::currentRowChanged,this,[this](int i){canvas_->select(videoIndex(i));updateTools();});
        connect(available_,&QComboBox::currentIndexChanged,this,[this](int){updateTools();});
        canvas_->setSelectionHandler([this](int i){layers_->setCurrentRow(rowForVideo(i));});
        timer_=new QTimer(this);timer_->setInterval(1500);
        connect(timer_,&QTimer::timeout,this,[this]{refresh();});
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
    void removeRow(int row){
        if(row<0||row>=layers_->count())return;
        const int v=videoIndex(row);
        selection_.set(layers_->item(row)->data(Qt::UserRole).toString().toStdString(),false);
        if(v>=0)canvas_->remove(v);
        delete layers_->takeItem(row);
        canvas_->select(videoIndex(layers_->currentRow()));
        updateTools();
    }
    void refresh(){
        applyResolution();
        std::vector<clipcore::Input> inputs;
        obs_enum_sources(collect,&inputs);
        if(selection_.update(std::move(inputs))){
            for(int i=layers_->count()-1;i>=0;--i){
                auto* item=layers_->item(i);
                const auto id=item->data(Qt::UserRole).toString().toStdString();
                if(!selection_.selected(id)){removeRow(i);continue;}
                refreshLayerLabel(i);
            }
            updatePicker();
        }
        status_->setText(outputs_.status());
    }
    void requestSave(){
        if(outputs_.busy())outputs_.tick(canvas_->snapshot());
        if(ready_)obs_frontend_save();
    }
    void saveLayout(obs_data_t* data){
        // While loading, keep the already supplied data instead of saving an empty UI.
        if(!ready_){
            if(pending_){
                obs_data_set_string(data,layoutKey,savedJson_.toUtf8().constData());
                obs_data_set_int(data,resolutionKey,resolutionMode_);
                obs_data_set_int(data,widthKey,manualWidth_);
            }
            return;
        }
        obs_data_set_int(data,resolutionKey,resolutionMode_);
        obs_data_set_int(data,widthKey,manualWidth_);
        QJsonArray rows;
        for(int i=0;i<layers_->count();++i){
            QJsonObject row;
            row["uuid"]=layers_->item(i)->data(Qt::UserRole).toString();
            if(isVideo(i)){
                auto t=canvas_->transform(videoIndex(i));
                auto r=t.rect;auto c=t.crop;
                row["transform"]=QJsonArray{r.x,r.y,r.w,r.h,c.left,c.top,c.right,c.bottom};
                row["stretch"]=t.stretch;
                row["visible"]=canvas_->layerVisible(videoIndex(i));
                row["locked"]=canvas_->layerLocked(videoIndex(i));
            }
            rows.append(row);
        }
        auto bytes=QJsonDocument(rows).toJson(QJsonDocument::Compact);
        obs_data_set_string(data,layoutKey,bytes.constData());
    }
    void clearLayout(){
        preview_->setChecked(false);canvas_->clear();layers_->clear();
        selection_=clipcore::SourceSelection{};updatePicker();
    }
    void queueLayout(obs_data_t* data){
        ready_=false;pending_=true;
        savedJson_=QString::fromUtf8(obs_data_get_string(data,layoutKey));
        const auto mode=obs_data_get_int(data,resolutionKey);
        resolutionMode_=mode>=Recording&&mode<=Manual?static_cast<ResolutionMode>(mode):Recording;
        const auto width=obs_data_get_int(data,widthKey);
        manualWidth_=width>=180&&width<=4320?clipcore::portrait_resolution(uint32_t(width),uint32_t(width)).width:1080;
        // OBS finishes restoring public sources before the next UI event.
        QTimer::singleShot(0,this,[this]{finishCollection();});
    }
    void finishCollection(){
        if(ready_)return;
        if(!pending_){ready_=true;refresh();syncExistingOutputs();return;}
        clearLayout();
        refresh();
        QJsonParseError error{};
        const auto doc=QJsonDocument::fromJson(savedJson_.toUtf8(),&error);
        if(error.error==QJsonParseError::NoError&&doc.isArray()){
            const auto rows=doc.array();
            for(const auto& value:rows){
                if(!value.isObject())continue;
                auto row=value.toObject();
                const auto uuid=row.value("uuid").toString();
                if(uuid.isEmpty()||selection_.selected(uuid.toStdString()))continue;
                auto& inputs=selection_.inputs();
                auto it=std::find_if(inputs.begin(),inputs.end(),[&](const auto& x){return x.uuid==uuid.toStdString();});
                if(it==inputs.end())continue;
                if(it->video&&!canvas_->add(uuid))continue;
                selection_.set(it->uuid,true);
                auto* item=new QListWidgetItem(label(*it),layers_);
                const QSignalBlocker blocker(layers_);
                item->setData(Qt::UserRole,uuid);
                item->setData(videoRole,it->video);
                if(it->video){
                    auto values=row.value("transform").toArray();
                    if(values.size()==8&&std::all_of(values.begin(),values.end(),[](const auto& v){return v.isDouble();})){
                        clipcore::Transform t{{values[0].toDouble(),values[1].toDouble(),values[2].toDouble(),values[3].toDouble()},
                            {values[4].toDouble(),values[5].toDouble(),values[6].toDouble(),values[7].toDouble()},row.value("stretch").toBool(false)};
                        canvas_->setTransform(canvas_->count()-1,t);
                    }
                    canvas_->setLayerVisible(canvas_->count()-1,row.value("visible").toBool(true));
                    canvas_->setLayerLocked(canvas_->count()-1,row.value("locked").toBool(false));
                    refreshLayerLabel(layers_->count()-1);
                }
            }
        }
        if(layers_->count()){layers_->setCurrentRow(0);canvas_->select(videoIndex(0));}
        pending_=false;ready_=true;updatePicker();syncExistingOutputs();
    }
    void pauseForCollection(){
        outputTimer_->stop();outputs_.shutdown();format_->setEnabled(true);
        if(ready_){
            auto* data=obs_data_create();
            saveLayout(data);
            savedJson_=QString::fromUtf8(obs_data_get_string(data,layoutKey));
            obs_data_release(data);
            pending_=true;ready_=false;
        }
        clearLayout();
    }
    void resetCollection(){
        // Cleanup occurs after the old scene collection was unloaded.
        ready_=false;pending_=false;savedJson_.clear();clearLayout();
        resolutionMode_=Recording;manualWidth_=1080;applyResolution();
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
    void syncExistingOutputs(){
        if(!ready_)return;
        if(obs_frontend_recording_active()&&!outputs_.recording())outputEvent(OBS_FRONTEND_EVENT_RECORDING_STARTED);
        if(obs_frontend_replay_buffer_active()&&!outputs_.replaying())outputEvent(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
    }
    void syncOutputs(){
        outputs_.tick(canvas_->snapshot());
        status_->setText(outputs_.status());
        format_->setEnabled(!outputs_.busy());
        if(!outputs_.busy()){outputTimer_->stop();applyResolution();}
    }
    void outputEvent(obs_frontend_event event){
        switch(event){
        case OBS_FRONTEND_EVENT_RECORDING_STARTED:
            if(ready_&&!outputs_.recording()){applyResolution();outputs_.startRecording(canvas_->snapshot());}
            break;
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
            if(ready_&&!outputs_.replaying()){applyResolution();outputs_.startReplay(canvas_->snapshot());}
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STOPPING:
        case OBS_FRONTEND_EVENT_RECORDING_STOPPED: outputs_.stopRecording();break;
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPING:
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED: outputs_.stopReplay();break;
        case OBS_FRONTEND_EVENT_RECORDING_PAUSED: outputs_.pauseRecording(true);break;
        case OBS_FRONTEND_EVENT_RECORDING_UNPAUSED: outputs_.pauseRecording(false);break;
        case OBS_FRONTEND_EVENT_PROFILE_CHANGING: outputs_.shutdown();break;
        default:return;
        }
        syncOutputs();
        if(outputs_.busy())outputTimer_->start();
    }
    ~ShortsDock() override{outputs_.shutdown();stopUpdateCheck();}
    void shutdown(){timer_->stop();outputTimer_->stop();outputs_.shutdown();stopUpdateCheck();canvas_->shutdown();}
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
    else if((event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED||event==OBS_FRONTEND_EVENT_FINISHED_LOADING)&&dock)dock->finishCollection();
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

