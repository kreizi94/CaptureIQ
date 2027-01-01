#pragma once
#include <QListWidget>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QCheckBox>
#include <QStyleOptionButton>
#include <QStyle>
#include <algorithm>
#include <QMouseEvent>
#include <QDropEvent>
#include <QDrag>
#include <QMimeData>
#include <QAbstractItemModel>
#include <QSignalBlocker>
#include <functional>

namespace captureiq {
constexpr int videoRole=Qt::UserRole+1;
constexpr int visibleRole=Qt::UserRole+2;
constexpr int lockedRole=Qt::UserRole+3;

class SourceDelegate final : public QStyledItemDelegate {
    QCheckBox* visibility_{};
    QCheckBox* lock_{};
    static QCheckBox* indicator(QWidget* parent,const QString& themeClass){
        auto* box=new QCheckBox(parent);
        box->setProperty("class",QStringLiteral("checkbox-icon ")+themeClass);
        box->setFocusPolicy(Qt::NoFocus);
        box->hide();box->ensurePolished();
        return box;
    }
    static void drawIndicator(QPainter* painter,QCheckBox* box,QPoint center,bool checked){
        // Draw the same themed checkbox primitive as the OBS Sources dock.
        // OBS supplies the correct visible/invisible and locked/unlocked
        // resources and sizes, including custom/Light/Dark themes.
        QStyleOptionButton state;
        state.initFrom(box);
        state.state&=~(QStyle::State_On|QStyle::State_Off|QStyle::State_NoChange|QStyle::State_HasFocus|QStyle::State_MouseOver);
        state.state|=checked?QStyle::State_On:QStyle::State_Off;
        const int width=box->style()->pixelMetric(QStyle::PM_IndicatorWidth,&state,box);
        const int height=box->style()->pixelMetric(QStyle::PM_IndicatorHeight,&state,box);
        state.rect=QRect(0,0,width,height);
        state.rect.moveCenter(center);
        box->style()->drawPrimitive(QStyle::PE_IndicatorCheckBox,&state,painter,box);
    }
public:
    explicit SourceDelegate(QWidget* parent):QStyledItemDelegate(parent),
        visibility_(indicator(parent,QStringLiteral("indicator-visibility"))),
        lock_(indicator(parent,QStringLiteral("indicator-lock"))){}
    static constexpr int buttonWidth=26;
    static constexpr int controlsWidth=2*buttonWidth+4;
    QSize sizeHint(const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        auto s=QStyledItemDelegate::sizeHint(option,index);
        s.setHeight(std::max(s.height()+4,25));return s;
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        QStyleOptionViewItem textOption(option);
        const bool video=index.data(videoRole).toBool();
        if(video)textOption.rect.adjust(0,0,-controlsWidth,0);
        painter->save();
        if(option.state & QStyle::State_Selected)
            painter->fillRect(option.rect,option.palette.highlight());
        QStyledItemDelegate::paint(painter,textOption,index);
        if(video){
            const int y=option.rect.center().y();
            const int eye=option.rect.right()-buttonWidth*3/2-2;
            const int lock=option.rect.right()-buttonWidth/2-2;
            drawIndicator(painter,visibility_,QPoint(eye,y),index.data(visibleRole).toBool());
            drawIndicator(painter,lock_,QPoint(lock,y),index.data(lockedRole).toBool());
        }
        painter->restore();
    }
};

class SourceList final : public QListWidget {
    QString draggedId_;
public:
    using Toggle=std::function<void(int,bool)>; // true: lock; false: visibility
    Toggle toggle;
    std::function<void()> reordered;
    explicit SourceList(QWidget* parent):QListWidget(parent){
        setItemDelegate(new SourceDelegate(this));
        setSelectionMode(QAbstractItemView::SingleSelection);
        setDragDropMode(QAbstractItemView::InternalMove);
        setDefaultDropAction(Qt::MoveAction);
        setDragDropOverwriteMode(false);
        setDropIndicatorShown(true);
        setAlternatingRowColors(false);
        setUniformItemSizes(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }
protected:
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton){
            auto* item=itemAt(e->pos());
            if(item && item->data(videoRole).toBool()){
                const auto r=visualItemRect(item);
                if(e->pos().x()>=r.right()-SourceDelegate::controlsWidth){
                    setCurrentItem(item);
                    if(toggle)toggle(row(item),e->pos().x()>=r.right()-SourceDelegate::buttonWidth-2);
                    e->accept();return;
                }
            }
        }
        QListWidget::mousePressEvent(e);
    }
    void startDrag(Qt::DropActions) override {
        if(!currentItem())return;
        draggedId_=currentItem()->data(Qt::UserRole).toString();
        auto* drag=new QDrag(this);
        drag->setMimeData(model()->mimeData(selectedIndexes()));
        drag->exec(Qt::MoveAction,Qt::MoveAction);
        draggedId_.clear();
        setState(QAbstractItemView::NoState);viewport()->update();
    }
    void dragEnterEvent(QDragEnterEvent* e) override {
        if(e->source()==this){e->setDropAction(Qt::MoveAction);e->accept();}else e->ignore();
    }
    void dragMoveEvent(QDragMoveEvent* e) override {
        if(e->source()!=this){e->ignore();return;}
        QListWidget::dragMoveEvent(e);
        e->setDropAction(Qt::MoveAction);e->accept();
    }
    void dropEvent(QDropEvent* e) override {
        if(e->source()!=this||draggedId_.isEmpty()){e->ignore();return;}
        int from=-1;
        for(int i=0;i<count();++i)if(item(i)->data(Qt::UserRole).toString()==draggedId_){from=i;break;}
        if(from<0){e->ignore();return;}
        const QPoint pos=e->position().toPoint();
        auto* target=itemAt(pos);
        int to=target?row(target)+(pos.y()>visualItemRect(target).center().y()?1:0):count();
        if(from<to)--to;
        to=std::clamp(to,0,count()-1);
        if(to!=from){
            {const QSignalBlocker block(this);auto* moved=takeItem(from);insertItem(to,moved);setCurrentItem(moved);}
            if(reordered)reordered();
        }
        e->setDropAction(Qt::MoveAction);e->accept();
    }
};
}
