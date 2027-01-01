#pragma once
#include <QListWidget>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QPainterPath>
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
public:
    using QStyledItemDelegate::QStyledItemDelegate;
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
            painter->setRenderHint(QPainter::Antialiasing);
            const auto ink=option.palette.color((option.state & QStyle::State_Selected)?QPalette::HighlightedText:QPalette::Text);
            QPen pen(ink,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
            painter->setPen(pen);painter->setBrush(Qt::NoBrush);
            const qreal y=option.rect.center().y()+.5;
            const qreal eye=option.rect.right()-buttonWidth*1.5-2;
            QPainterPath outline;
            outline.moveTo(eye-8,y);outline.quadTo(eye,y-9,eye+8,y);outline.quadTo(eye,y+9,eye-8,y);
            painter->drawPath(outline);painter->drawEllipse(QPointF(eye,y),2.6,2.6);
            if(!index.data(visibleRole).toBool())painter->drawLine(QPointF(eye-8,y+7),QPointF(eye+8,y-7));
            const qreal lock=option.rect.right()-buttonWidth*.5-2;
            const bool locked=index.data(lockedRole).toBool();
            QRectF body(lock-5,y-1,10,8);
            if(locked)painter->setBrush(QBrush(ink));else painter->setBrush(Qt::NoBrush);painter->drawRoundedRect(body,1.4,1.4);
            painter->setBrush(Qt::NoBrush);
            QPainterPath shackle;
            shackle.moveTo(lock-3,y-1);shackle.lineTo(lock-3,y-5);
            shackle.cubicTo(lock-3,y-10,lock+3,y-10,lock+3,y-5);
            shackle.lineTo(lock+3,locked?y-1:y-4);
            painter->drawPath(shackle);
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
