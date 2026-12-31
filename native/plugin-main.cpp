#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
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
    return "Read-only source selection and recording status prototype";
}

namespace {
constexpr const char* dockId = "org.obs-clip-core.sources";
std::string copy(const char* p) { return p ? p : ""; }

bool collect(void* context, obs_source_t* source) {
    auto& inputs = *static_cast<std::vector<clipcore::Input>*>(context);
    const auto flags = obs_source_get_output_flags(source);
    inputs.push_back({copy(obs_source_get_uuid(source)), copy(obs_source_get_name(source)),
                      copy(obs_source_get_id(source)), bool(flags & OBS_SOURCE_AUDIO),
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
            auto* type=new QTableWidgetItem(input.audio&&input.video?tr("Audio + Video"):input.audio?tr("Audio"):tr("Video"));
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
QPointer<SourcesDock> dock;
bool added=false;
void removeDock() {
    if(!added) return;
    added=false;
    // The frontend owns the embedded QWidget after successful registration.
    obs_frontend_remove_dock(dockId);
    dock=nullptr;
}
void frontendEvent(enum obs_frontend_event event,void*) {
    if(event==OBS_FRONTEND_EVENT_EXIT) removeDock();
}
}
bool obs_module_load(void) {
    if(!obs_frontend_get_main_window()) return false;
    dock=new SourcesDock;
    if(!obs_frontend_add_dock_by_id(dockId,"CaptureIQ – Sources",dock.data())) {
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
