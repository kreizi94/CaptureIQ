#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QComboBox>
#include <QListWidget>
#include <QStackedWidget>
#include <QSet>
#include "video_canvas.hpp"
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QPointer>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QHideEvent>
#include "../src/source_selection.hpp"

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_description(void) {
    return "CaptureIQ Studio preview and source selection prototype";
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

class SourcesDock final : public QWidget {
    clipcore::SourceSelection selection_;
    QTableWidget* table_;
    QLabel* status_;
    QTimer* timer_;
public:
    SourcesDock() {
        auto* layout = new QVBoxLayout(this);
        auto* description = new QLabel(tr("Testmodus: Auswahl ohne Aufnahme, Analyse oder Pufferbetrieb."));
        description->setWordWrap(true);
        layout->addWidget(description);
        status_ = new QLabel(tr("OBS-Status wird gelesen …"));
        layout->addWidget(status_);
        table_ = new QTableWidget(0,5,this);
        table_->setHorizontalHeaderLabels({tr("Quelle"),tr("Art"),tr("Aufnahme"),tr("Analyse"),tr("Puffer")});
        table_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table_->verticalHeader()->hide();
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout->addWidget(table_);
        auto* refreshButton = new QPushButton(tr("Quellen aktualisieren"),this);
        layout->addWidget(refreshButton);
        timer_=new QTimer(this);
        timer_->setInterval(1500);
        connect(timer_, &QTimer::timeout, this, [this]{refresh();});
        connect(refreshButton, &QPushButton::clicked, this, [this]{refresh();});
        connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item){
            if (item->column()<2) return;
            auto* identity=table_->item(item->row(),0);
            if(!identity) return;
            const auto id=identity->data(Qt::UserRole).toString().toStdString();
            auto choice=selection_.choice(id);
            const bool checked=item->checkState()==Qt::Checked;
            if(item->column()==2) choice.record=checked;
            if(item->column()==3) choice.analyze=checked;
            if(item->column()==4) choice.replay=checked;
            selection_.set(id,choice);
        });
    }
    void refresh() {
        std::vector<clipcore::Input> inputs;
        obs_enum_sources(collect,&inputs);
        const bool changed=selection_.update(std::move(inputs));
        status_->setText(tr("OBS-Aufnahme: %1 | %2 Quellen")
            .arg(obs_frontend_recording_active()?tr("Aktiv"):tr("Inaktiv"))
            .arg(static_cast<qulonglong>(selection_.inputs().size())));
        if(!changed) return;
        const QSignalBlocker blocker(table_);
        table_->setRowCount(static_cast<int>(selection_.inputs().size()));
        int row=0;
        for(const auto& input:selection_.inputs()) {
            auto* name=new QTableWidgetItem(QString::fromStdString(input.name));
            name->setData(Qt::UserRole,QString::fromStdString(input.uuid));
            name->setToolTip(QString::fromStdString(input.kind));
            name->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
            table_->setItem(row,0,name);
            auto* type=new QTableWidgetItem(input.kind=="group"?tr("Gruppe"):input.audio&&input.video?tr("Audio + Video"):input.audio?tr("Audio"):tr("Video"));
            type->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
            table_->setItem(row,1,type);
            const auto c=selection_.choice(input.uuid);
            const bool choices[]={c.record,c.analyze,c.replay};
            for(int col=2;col<5;++col) {
                auto* item=new QTableWidgetItem();
                item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsUserCheckable);
                item->setCheckState(choices[col-2]?Qt::Checked:Qt::Unchecked);
                table_->setItem(row,col,item);
            }
            ++row;
        }
    }
protected:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        refresh();
        timer_->start();
    }
    void hideEvent(QHideEvent* event) override {
        timer_->stop();
        QWidget::hideEvent(event);
    }
};
class StudioDock final : public QWidget {
    VideoCanvas* canvas_;
    QStackedWidget* stack_;
    QComboBox* available_;
    QListWidget* layers_;
    QPushButton* preview_;
    QLabel* status_;
    QDialog* settings_;
    QTimer* timer_;
public:
    StudioDock() {
        auto* layout=new QVBoxLayout(this);
        auto* header=new QHBoxLayout;
        auto* title=new QLabel(tr("Shorts · 9:16"),this);
        auto* settingsButton=new QPushButton(tr("Einstellungen"),this);
        preview_=new QPushButton(tr("Vorschau starten"),this);
        preview_->setCheckable(true);
        header->addWidget(title);header->addStretch();
        header->addWidget(preview_);header->addWidget(settingsButton);
        layout->addLayout(header);
        stack_=new QStackedWidget(this);
        auto* paused=new QLabel(tr("Vorschau pausiert"),stack_);
        paused->setAlignment(Qt::AlignCenter);
        paused->setStyleSheet("background: #17191d; color: #e0e0e0;");
        paused->setMinimumHeight(230);
        stack_->addWidget(paused);
        canvas_=new VideoCanvas(stack_);
        stack_->addWidget(canvas_);
        stack_->setCurrentIndex(0);
        layout->addWidget(stack_,1);
        auto* addRow=new QHBoxLayout;
        available_=new QComboBox(this);
        auto* add=new QPushButton(tr("Hinzufügen"),this);
        addRow->addWidget(available_,1);addRow->addWidget(add);
        layout->addLayout(addRow);
        layers_=new QListWidget(this);
        layers_->setMaximumHeight(110);
        layout->addWidget(layers_);
        auto* tools=new QHBoxLayout;
        auto* smaller=new QPushButton(tr("− Größe"),this);
        auto* larger=new QPushButton(tr("+ Größe"),this);
        auto* back=new QPushButton(tr("Nach hinten"),this);
        auto* front=new QPushButton(tr("Nach vorne"),this);
        auto* remove=new QPushButton(tr("Entfernen"),this);
        tools->addWidget(smaller);tools->addWidget(larger);tools->addWidget(back);tools->addWidget(front);tools->addWidget(remove);
        layout->addLayout(tools);
        status_=new QLabel(tr("Layout-Test · Keine zusätzliche Aufnahme"),this);
        status_->setWordWrap(true);layout->addWidget(status_);
        settings_=new QDialog(this);
        settings_->setWindowTitle(tr("CaptureIQ – Einstellungen"));
        auto* settingsLayout=new QVBoxLayout(settings_);
        settingsLayout->addWidget(new SourcesDock());
        auto* done=new QPushButton(tr("Schließen"),settings_);
        settingsLayout->addWidget(done);
        settings_->resize(680,520);
        connect(done,&QPushButton::clicked,settings_,&QDialog::hide);
        connect(settingsButton,&QPushButton::clicked,this,[this]{settings_->show();settings_->raise();});
        connect(preview_,&QPushButton::toggled,this,[this](bool on){
            if(on){stack_->setCurrentIndex(1);canvas_->setPreview(true);}
            else{canvas_->setPreview(false);stack_->setCurrentIndex(0);}
            preview_->setText(on?tr("Vorschau pausieren"):tr("Vorschau starten"));
        });
        connect(add,&QPushButton::clicked,this,[this]{
            auto id=available_->currentData().toString();
            if(id.isEmpty()||!canvas_->add(id))return;
            auto* item=new QListWidgetItem(available_->currentText(),layers_);
            item->setData(Qt::UserRole,id);
            layers_->setCurrentRow(layers_->count()-1);
        });
        connect(remove,&QPushButton::clicked,this,[this]{removeRow(layers_->currentRow());});
        connect(back,&QPushButton::clicked,this,[this]{moveRow(layers_->currentRow(),-1);});
        connect(front,&QPushButton::clicked,this,[this]{moveRow(layers_->currentRow(),1);});
        connect(smaller,&QPushButton::clicked,this,[this]{canvas_->scaleSelected(0.9);});
        connect(larger,&QPushButton::clicked,this,[this]{canvas_->scaleSelected(1.0/0.9);});
        connect(layers_,&QListWidget::currentRowChanged,this,[this](int i){canvas_->select(i);});
        canvas_->setSelectionHandler([this](int i){layers_->setCurrentRow(i);});
        timer_=new QTimer(this);timer_->setInterval(1500);
        connect(timer_,&QTimer::timeout,this,[this]{refresh();});
    }
    void moveRow(int i,int delta){
        int target=i+delta;
        if(!canvas_->moveLayer(i,target))return;
        auto* item=layers_->takeItem(i);
        layers_->insertItem(target,item);
        layers_->setCurrentRow(target);
        canvas_->select(target);
    }
    void removeRow(int i){
        if(i<0||i>=layers_->count())return;
        canvas_->remove(i);
        delete layers_->takeItem(i);
        canvas_->select(layers_->currentRow());
    }
    void refresh(){
        std::vector<clipcore::Input> inputs;
        obs_enum_sources(collect,&inputs);
        std::sort(inputs.begin(),inputs.end(),[](const auto& a,const auto& b){return a.name<b.name;});
        const QString previous=available_->currentData().toString();
        QSet<QString> seen;
        QSignalBlocker blocker(available_);
        available_->clear();
        for(const auto& x:inputs){
            if(!x.video||x.uuid.empty())continue;
            const auto id=QString::fromStdString(x.uuid);
            if(seen.contains(id))continue;
            seen.insert(id);
            auto text=QString::fromStdString(x.name);
            if(x.kind=="group")text+=tr(" (Gruppe)");
            available_->addItem(text,id);
            for(int i=0;i<layers_->count();++i)
                if(layers_->item(i)->data(Qt::UserRole).toString()==id)layers_->item(i)->setText(text);
        }
        int index=available_->findData(previous);
        if(index>=0)available_->setCurrentIndex(index);
        for(int i=layers_->count()-1;i>=0;--i)
            if(!seen.contains(layers_->item(i)->data(Qt::UserRole).toString()))removeRow(i);
        status_->setText(tr("Layout-Test · OBS-Aufnahme: %1 · Keine zusätzliche Aufnahme")
            .arg(obs_frontend_recording_active()?tr("Aktiv"):tr("Inaktiv")));
    }
    void resetCollection(){preview_->setChecked(false);canvas_->clear();layers_->clear();}
    void shutdown(){timer_->stop();settings_->close();canvas_->shutdown();}
protected:
    void showEvent(QShowEvent* e) override{QWidget::showEvent(e);refresh();timer_->start();}
    void hideEvent(QHideEvent* e) override{
        timer_->stop();preview_->setChecked(false);QWidget::hideEvent(e);
    }
};
QPointer<StudioDock> dock;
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
    else if(event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING && dock)dock->resetCollection();
}
}
bool obs_module_load(void) {
    if(!obs_frontend_get_main_window()) return false;
    dock=new StudioDock;
    if(!obs_frontend_add_dock_by_id(dockId,"CaptureIQ Studio",dock.data())) {
        delete dock.data();
        dock=nullptr;
        return false;
    }
    added=true;
    obs_frontend_add_event_callback(frontendEvent,nullptr);
    return true;
}
void obs_module_unload(void) {
    obs_frontend_remove_event_callback(frontendEvent,nullptr);
    removeDock();
}
