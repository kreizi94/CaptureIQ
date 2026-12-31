#pragma once
#include <obs.h>
#include <graphics/graphics.h>
#include <QWidget>
#include <QSizePolicy>
#include <QWindow>
#include <QScreen>
#include <QMouseEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QResizeEvent>
#include <QPlatformSurfaceEvent>
#include <QTimer>
#include <QString>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>
#include <algorithm>
#include <cmath>
#include "../src/layout_geometry.hpp"

class VideoCanvas final : public QWidget {
    using Source = std::shared_ptr<obs_source_t>;
    struct Layer { Source source; QString uuid; clipcore::Rect rect; };
    mutable std::mutex mutex_;
    std::vector<Layer> layers_;
    obs_display_t* display_{};
    bool enabled_{};
    bool showing_{};
    int selected_{-1};
    bool dragging_{};
    QPointF last_;
    std::function<void(int)> selectionChanged_;
    static constexpr double ratio=9.0/16.0;
    static constexpr float canvasW=1080,canvasH=1920;
    static Source acquire(const QString& uuid) {
        auto* source=obs_get_source_by_uuid(uuid.toUtf8().constData());
        return source?Source(source,obs_source_release):Source{};
    }
    void setShowing(bool on) {
        if(showing_==on)return;
        showing_=on;
        std::vector<Source> refs;
        {std::lock_guard<std::mutex> lock(mutex_);for(const auto& l:layers_)refs.push_back(l.source);}
        for(const auto& s:refs) {
            if(on)obs_source_inc_showing(s.get());
            else obs_source_dec_showing(s.get());
        }
    }
    void createDisplay() {
        if(!enabled_||display_||!isVisible()||!windowHandle()||!windowHandle()->isExposed())return;
        if(width()<2||height()<2)return;
        gs_init_data info{};
#if defined(__APPLE__)
        info.window.view=reinterpret_cast<id>(windowHandle()->winId());
#elif defined(_WIN32)
        info.window.hwnd=reinterpret_cast<void*>(windowHandle()->winId());
#else
        return;
#endif
        info.cx=static_cast<uint32_t>(std::lround(width()*devicePixelRatioF()));
        info.cy=static_cast<uint32_t>(std::lround(height()*devicePixelRatioF()));
        info.format=GS_BGRA;info.zsformat=GS_ZS_NONE;
        display_=obs_display_create(&info,0xFF17191D);
        if(!display_)return;
        setShowing(true);
        obs_display_add_draw_callback(display_,&VideoCanvas::draw,this);
    }
    void destroyDisplay() {
        if(display_) {
            obs_display_remove_draw_callback(display_,&VideoCanvas::draw,this);
            obs_display_destroy(display_);
            display_=nullptr;
        }
        setShowing(false);
        dragging_=false;
    }
    static void draw(void* param,uint32_t cx,uint32_t cy) {
        auto* self=static_cast<VideoCanvas*>(param);
        std::vector<Layer> layers;
        {std::lock_guard<std::mutex> lock(self->mutex_);layers=self->layers_;}
        auto view=clipcore::viewport(cx,cy,ratio);
        if(view.w<1||view.h<1)return;
        gs_viewport_push();gs_projection_push();gs_matrix_push();
        gs_set_viewport(static_cast<int>(view.x),static_cast<int>(view.y),
                        static_cast<int>(view.w),static_cast<int>(view.h));
        gs_ortho(0,canvasW,0,canvasH,-100,100);
        gs_matrix_identity();
        for(const auto& l:layers) {
            uint32_t w=obs_source_get_width(l.source.get()),h=obs_source_get_height(l.source.get());
            if(!w||!h)continue;
            const float maxW=static_cast<float>(l.rect.w*canvasW), maxH=static_cast<float>(l.rect.h*canvasH);
            const float scale=std::min(maxW/w,maxH/h);
            gs_matrix_push();
            gs_matrix_translate3f(static_cast<float>(l.rect.x*canvasW)+(maxW-w*scale)/2,
                                  static_cast<float>(l.rect.y*canvasH)+(maxH-h*scale)/2,0);
            gs_matrix_scale3f(scale,scale,1);
            obs_source_video_render(l.source.get());
            gs_matrix_pop();
        }
        gs_matrix_pop();gs_projection_pop();gs_viewport_pop();
    }
protected:
    QPaintEngine* paintEngine() const override{return nullptr;}
    void paintEvent(QPaintEvent*) override{createDisplay();}
    void showEvent(QShowEvent* e) override{
        QWidget::showEvent(e);
        QTimer::singleShot(0,this,[this]{createDisplay();});
    }
    void hideEvent(QHideEvent* e) override{destroyDisplay();QWidget::hideEvent(e);}
    void resizeEvent(QResizeEvent* e) override{
        QWidget::resizeEvent(e);createDisplay();
        if(display_&&width()>1&&height()>1)
            obs_display_resize(display_,static_cast<uint32_t>(std::lround(width()*devicePixelRatioF())),
                static_cast<uint32_t>(std::lround(height()*devicePixelRatioF())));
    }
    bool eventFilter(QObject* o,QEvent* e) override{
        if(e->type()==QEvent::PlatformSurface) {
            auto* s=static_cast<QPlatformSurfaceEvent*>(e);
            if(s->surfaceEventType()==QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)destroyDisplay();
            else QTimer::singleShot(0,this,[this]{createDisplay();});
        }
        // Native preview windows may receive mouse events before QWidget does.
        if(o==windowHandle()){
            switch(e->type()){
                case QEvent::MouseButtonPress:
                    if(beginDrag(static_cast<QMouseEvent*>(e)))return true;
                    break;
                case QEvent::MouseMove:
                    if(continueDrag(static_cast<QMouseEvent*>(e)))return true;
                    break;
                case QEvent::MouseButtonRelease:
                    if(endDrag(static_cast<QMouseEvent*>(e)))return true;
                    break;
                default:break;
            }
        }
        return QWidget::eventFilter(o,e);
    }
    bool beginDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!display_)return false;
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        const double x=(e->position().x()-v.x)/v.w,y=(e->position().y()-v.y)/v.h;
        int hit=-1;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // The chosen list layer takes precedence even if an overlay covers it.
            if(selected_>=0&&static_cast<size_t>(selected_)<layers_.size())hit=selected_;
            else for(int i=static_cast<int>(layers_.size())-1;i>=0;--i)
                if(layers_[static_cast<size_t>(i)].rect.contains(x,y)){hit=i;break;}
        }
        if(hit<0)return false;
        if(hit!=selected_){
            selected_=hit;
            if(selectionChanged_)selectionChanged_(hit);
        }
        last_=e->position();
        dragging_=true;
        e->accept();
        return true;
    }
    bool continueDrag(QMouseEvent* e){
        if(!dragging_||selected_<0)return false;
        if(!(e->buttons()&Qt::LeftButton)){dragging_=false;return false;}
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        QPointF delta=e->position()-last_;last_=e->position();
        std::lock_guard<std::mutex> lock(mutex_);
        if(static_cast<size_t>(selected_)<layers_.size()){
            auto& r=layers_[static_cast<size_t>(selected_)].rect;
            r=clipcore::move_layer(r,delta.x()/v.w,delta.y()/v.h);
        }
        e->accept();
        return true;
    }
    bool endDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!dragging_)return false;
        dragging_=false;
        e->accept();
        return true;
    }
    void mousePressEvent(QMouseEvent* e) override{if(!beginDrag(e))QWidget::mousePressEvent(e);}
    void mouseMoveEvent(QMouseEvent* e) override{if(!continueDrag(e))QWidget::mouseMoveEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e) override{if(!endDrag(e))QWidget::mouseReleaseEvent(e);}
public:
    explicit VideoCanvas(QWidget* parent=nullptr):QWidget(parent){
        setMinimumSize(1,1);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        setMouseTracking(true);
        setAttribute(Qt::WA_NativeWindow);setAttribute(Qt::WA_DontCreateNativeAncestors);
        setAttribute(Qt::WA_PaintOnScreen);setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        winId();
        if(windowHandle()){
            windowHandle()->installEventFilter(this);
            connect(windowHandle(),&QWindow::visibleChanged,this,[this](bool visible){
                if(visible)QTimer::singleShot(0,this,[this]{createDisplay();});
                else destroyDisplay();
            });
            connect(windowHandle(),&QWindow::screenChanged,this,[this](QScreen*){
                destroyDisplay();
                QTimer::singleShot(0,this,[this]{createDisplay();});
            });
        }
    }
    ~VideoCanvas() override{
        shutdown();
        if(windowHandle()){windowHandle()->removeEventFilter(this);disconnect(windowHandle(),nullptr,this,nullptr);}
    }
    void setPreview(bool on){enabled_=on;if(on)createDisplay();else destroyDisplay();}
    void shutdown(){enabled_=false;destroyDisplay();std::lock_guard<std::mutex> lock(mutex_);layers_.clear();}
    void setSelectionHandler(std::function<void(int)> f){selectionChanged_=std::move(f);}
    void select(int row){selected_=row;dragging_=false;}
    bool add(const QString& uuid){
        auto s=acquire(uuid);if(!s||!(obs_source_get_output_flags(s.get())&OBS_SOURCE_VIDEO))return false;
        uint32_t w=obs_source_get_width(s.get()),h=obs_source_get_height(s.get());
        {std::lock_guard<std::mutex> lock(mutex_);
         if(std::any_of(layers_.begin(),layers_.end(),[&](const Layer& l){return l.uuid==uuid;}))return false;
         auto r=clipcore::initial_layer(h?double(w)/h:16.0/9.0,layers_.size());
         layers_.push_back({s,uuid,r});}
        if(showing_)obs_source_inc_showing(s.get());
        return true;
    }
    void remove(int i){
        Source old;
        {std::lock_guard<std::mutex> lock(mutex_);
         if(i<0||static_cast<size_t>(i)>=layers_.size())return;
         old=layers_[static_cast<size_t>(i)].source;
         layers_.erase(layers_.begin()+i);}
        if(showing_)obs_source_dec_showing(old.get());
        select(-1);
    }
    bool moveLayer(int from,int to){
        std::lock_guard<std::mutex> lock(mutex_);
        if(from<0||to<0||static_cast<size_t>(from)>=layers_.size()||static_cast<size_t>(to)>=layers_.size())return false;
        std::swap(layers_[static_cast<size_t>(from)],layers_[static_cast<size_t>(to)]);
        selected_=to;dragging_=false;return true;
    }
    void clear(){
        while(count()>0)remove(count()-1);
    }
    int count() const{std::lock_guard<std::mutex> lock(mutex_);return static_cast<int>(layers_.size());}
    void scaleSelected(double factor){
        std::lock_guard<std::mutex> lock(mutex_);
        if(selected_>=0&&static_cast<size_t>(selected_)<layers_.size()) {
            auto& r=layers_[static_cast<size_t>(selected_)].rect;r=clipcore::resize_layer(r,factor);
        }
    }
};
