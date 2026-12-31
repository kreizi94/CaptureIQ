#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QListWidget>
#include <QStackedWidget>
#include "video_canvas.hpp"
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
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#ifndef CAPTUREIQ_BUILD
#define CAPTUREIQ_BUILD 0
#endif
#ifndef CAPTUREIQ_BUILD_ATTEMPT
#define CAPTUREIQ_BUILD_ATTEMPT 0
#endif
#ifndef CAPTUREIQ_VERSION
#define CAPTUREIQ_VERSION "0.6.3-dev"
#endif
#include "../src/source_selection.hpp"

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_description(void) {
    return "CaptureIQ Shorts preview and source selection prototype";
}

namespace {
constexpr const char* dockId = "org.obs-clip-core.sources";
std::string copy(const char* p) { return p ? p : ""; }

bool collect(void* context, obs_source_t* source) {
    auto& inputs = *static_cast<std::vector<clipcore::Input>*>(context);
    const auto flags = obs_source_get_output_flags(source);
    inputs.push_back({copy(obs_source_get_uuid(source)), copy(obs_source_get_name(source)),
                      obs_source_is_group(source)?"group":copy(obs_source_get_id(source)), bool(flags & OBS_SOURCE_AUDIO),
                      bool(flags & OBS_SOURCE_VIDEO)});
    return true;
}

// Keep the native display itself portrait, not a wide display with black bars.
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
    QStackedWidget* stack_;
    QComboBox* available_;
    QListWidget* layers_;
    QPushButton* preview_;
    QPushButton* add_;
    QPushButton* smaller_;
    QPushButton* larger_;
    QPushButton* back_;
    QPushButton* front_;
    QPushButton* remove_;
    QPushButton* crop_;
    QPushButton* resetCrop_;
    bool ready_{};
    bool pending_{};
    QString savedJson_;
    static constexpr const char* layoutKey="captureiq_shorts_layout_v1";
    QLabel* status_;
    QTimer* timer_;
    QLabel* updateLink_{};
    QNetworkAccessManager* updateNetwork_{};
    QTimer* updateTimer_{};
    QString updateTag_;
    bool updateInFlight_{};
    bool dockTabActive_{true};
    void syncPreview() {
        const bool active=preview_->isChecked() && dockTabActive_ && isVisible();
        if(active){stack_->setCurrentIndex(1);canvas_->setPreview(true);}
        else{canvas_->setPreview(false);stack_->setCurrentIndex(0);}
    }
    void checkForUpdate() {
        if(updateInFlight_)return;
        updateInFlight_=true;
        QNetworkRequest request(QUrl("https://api.github.com/repos/kreizi94/CaptureIQ/releases?per_page=30"));
        request.setRawHeader("Accept","application/vnd.github+json");
        request.setRawHeader("User-Agent","CaptureIQ-Shorts");
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
        auto* reply=updateNetwork_->get(request);
        connect(reply,&QNetworkReply::finished,this,[this,reply]{
            updateInFlight_=false;
            const auto body=reply->readAll();
            if(reply->error()==QNetworkReply::NoError && body.size()<=2*1024*1024){
                QJsonParseError error{};
                const auto doc=QJsonDocument::fromJson(body,&error);
                if(error.error==QJsonParseError::NoError && doc.isArray()){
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
                }
            }
            reply->deleteLater();
        });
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
    void updateTools(){
        const int row=layers_->currentRow(), v=videoIndex(row);
        remove_->setEnabled(row>=0);
        smaller_->setEnabled(v>=0);larger_->setEnabled(v>=0);
        back_->setEnabled(v>0);front_->setEnabled(v>=0&&v+1<canvas_->count());
        crop_->setEnabled(v>=0);resetCrop_->setEnabled(v>=0);
        add_->setEnabled(available_->currentIndex()>=0);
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
        auto* format=new QLabel(tr("9:16 · 1080 × 1920"),this);
        format->setToolTip(tr("CaptureIQ Shorts %1 (Build %2.%3)").arg(QStringLiteral(CAPTUREIQ_VERSION)).arg(CAPTUREIQ_BUILD).arg(CAPTUREIQ_BUILD_ATTEMPT));
        header->addWidget(format);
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
        updateNetwork_=new QNetworkAccessManager(this);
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
        auto* tools=new QHBoxLayout;
        smaller_=new QPushButton(tr("−"),this);
        larger_=new QPushButton(tr("+"),this);
        back_=new QPushButton(tr("↓"),this);
        front_=new QPushButton(tr("↑"),this);
        remove_=new QPushButton(tr("Entfernen"),this);
        smaller_->setToolTip(tr("Verkleinern"));larger_->setToolTip(tr("Vergrößern"));
        back_->setToolTip(tr("Eine Ebene nach hinten"));front_->setToolTip(tr("Eine Ebene nach vorne"));
        tools->addWidget(smaller_);tools->addWidget(larger_);tools->addWidget(back_);tools->addWidget(front_);tools->addWidget(remove_);
        layout->addLayout(tools);
        auto* cropTools=new QHBoxLayout;
        crop_=new QPushButton(tr("Zuschneiden"),this);
        crop_->setCheckable(true);
        crop_->setToolTip(tr("Grüne Griffe: Kanten der ausgewählten Quelle zuschneiden"));
        resetCrop_=new QPushButton(tr("Zuschnitt zurücksetzen"),this);
        cropTools->addWidget(crop_);cropTools->addWidget(resetCrop_);
        layout->addLayout(cropTools);
        status_=new QLabel(tr("Layout-Test · Keine zusätzliche Aufnahme"),this);
        status_->setWordWrap(true);layout->addWidget(status_);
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
            item->setData(Qt::UserRole,id);
            item->setData(videoRole,video);
            layers_->setCurrentRow(layers_->count()-1);
            updatePicker();
            requestSave();
        });
        connect(remove_,&QPushButton::clicked,this,[this]{removeRow(layers_->currentRow());updatePicker();requestSave();});
        connect(back_,&QPushButton::clicked,this,[this]{moveRow(layers_->currentRow(),-1);});
        connect(front_,&QPushButton::clicked,this,[this]{moveRow(layers_->currentRow(),1);});
        connect(smaller_,&QPushButton::clicked,this,[this]{canvas_->scaleSelected(0.9);});
        connect(larger_,&QPushButton::clicked,this,[this]{canvas_->scaleSelected(1.0/0.9);});
        connect(crop_,&QPushButton::toggled,this,[this](bool on){canvas_->setCropMode(on);});
        connect(resetCrop_,&QPushButton::clicked,this,[this]{canvas_->resetCrop();});
        canvas_->setChangedHandler([this]{requestSave();});
        connect(layers_,&QListWidget::currentRowChanged,this,[this](int i){canvas_->select(videoIndex(i));updateTools();});
        connect(available_,&QComboBox::currentIndexChanged,this,[this](int){updateTools();});
        canvas_->setSelectionHandler([this](int i){layers_->setCurrentRow(rowForVideo(i));});
        timer_=new QTimer(this);timer_->setInterval(1500);
        connect(timer_,&QTimer::timeout,this,[this]{refresh();});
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
        std::vector<clipcore::Input> inputs;
        obs_enum_sources(collect,&inputs);
        if(selection_.update(std::move(inputs))){
            for(int i=layers_->count()-1;i>=0;--i){
                auto* item=layers_->item(i);
                const auto id=item->data(Qt::UserRole).toString().toStdString();
                if(!selection_.selected(id)){removeRow(i);continue;}
                for(const auto& x:selection_.inputs())if(x.uuid==id){
                    item->setText(label(x));break;
                }
            }
            updatePicker();
        }
        status_->setText(tr("Layout-Test · OBS-Aufnahme: %1")
            .arg(obs_frontend_recording_active()?tr("Aktiv"):tr("Inaktiv")));
    }
    void requestSave(){
        if(ready_)obs_frontend_save();
    }
    void saveLayout(obs_data_t* data){
        // While loading, keep the already supplied data instead of saving an empty UI.
        if(!ready_){
            if(pending_)obs_data_set_string(data,layoutKey,savedJson_.toUtf8().constData());
            return;
        }
        QJsonArray rows;
        for(int i=0;i<layers_->count();++i){
            QJsonObject row;
            row["uuid"]=layers_->item(i)->data(Qt::UserRole).toString();
            if(isVideo(i)){
                auto t=canvas_->transform(videoIndex(i));
                auto r=t.rect;auto c=t.crop;
                row["transform"]=QJsonArray{r.x,r.y,r.w,r.h,c.left,c.top,c.right,c.bottom};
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
        // OBS finishes restoring public sources before the next UI event.
        QTimer::singleShot(0,this,[this]{finishCollection();});
    }
    void finishCollection(){
        if(ready_)return;
        if(!pending_){ready_=true;refresh();return;}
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
                item->setData(Qt::UserRole,uuid);
                item->setData(videoRole,it->video);
                if(it->video){
                    auto values=row.value("transform").toArray();
                    if(values.size()==8&&std::all_of(values.begin(),values.end(),[](const auto& v){return v.isDouble();})){
                        clipcore::Transform t{{values[0].toDouble(),values[1].toDouble(),values[2].toDouble(),values[3].toDouble()},
                            {values[4].toDouble(),values[5].toDouble(),values[6].toDouble(),values[7].toDouble()}};
                        canvas_->setTransform(canvas_->count()-1,t);
                    }
                }
            }
        }
        if(layers_->count())layers_->setCurrentRow(0);
        pending_=false;ready_=true;updatePicker();
    }
    void pauseForCollection(){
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
    void shutdown(){timer_->stop();updateTimer_->stop();canvas_->shutdown();}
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
}
void collectionSave(obs_data_t* data,bool saving,void*){
    if(!dock||!data)return;
    if(saving)dock->saveLayout(data);
    else dock->queueLayout(data);
}
}
bool obs_module_load(void) {
    if(!obs_frontend_get_main_window()) return false;
    dock=new ShortsDock;
    if(!obs_frontend_add_dock_by_id(dockId,"CaptureIQ Shorts",dock.data())) {
        delete dock.data();
        dock=nullptr;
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
}
