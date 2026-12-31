#pragma once
#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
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
    struct Layer { Source source; QString uuid; clipcore::Transform transform; };
    mutable std::mutex mutex_;
    std::vector<Layer> layers_;
    obs_display_t* display_{};
    bool enabled_{};
    bool showing_{};
    int selected_{-1};
    bool dragging_{};
    bool cropMode_{};
    unsigned dragEdges_{};
    bool dragCrop_{};
    QPointF dragStart_;
    clipcore::Transform dragOriginal_;
    std::function<void()> changed_;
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
    static void box(gs_effect_t* effect,float x,float y,float w,float h){
        gs_matrix_push();
        gs_matrix_translate3f(x,y,0);
        gs_matrix_scale3f(w,h,1);
        while(gs_effect_loop(effect,"Solid"))gs_draw_sprite(nullptr,0,1,1);
        gs_matrix_pop();
    }
    static void draw(void* param,uint32_t cx,uint32_t cy) {
        auto* self=static_cast<VideoCanvas*>(param);
        std::vector<Layer> layers;int selected;bool cropMode;
        {std::lock_guard<std::mutex> lock(self->mutex_);layers=self->layers_;selected=self->selected_;cropMode=self->cropMode_;}
        auto view=clipcore::viewport(cx,cy,ratio);
        if(view.w<1||view.h<1)return;
        gs_viewport_push();gs_projection_push();gs_matrix_push();
        for(const auto& l:layers) {
            uint32_t w=obs_source_get_width(l.source.get()),h=obs_source_get_height(l.source.get());
            if(!w||!h)continue;
            const auto& r=l.transform.rect;
            auto visible=clipcore::intersection(clipcore::visible_rect(l.transform),{0,0,1,1});
            if(visible.w<=0||visible.h<=0)continue;
            // Match the projection to the cropped viewport. This clips the
            // source without altering the source itself or adding a render pass.
            int x=int(std::lround(view.x+visible.x*view.w)),y=int(std::lround(view.y+visible.y*view.h));
            int right=int(std::lround(view.x+(visible.x+visible.w)*view.w));
            int bottom=int(std::lround(view.y+(visible.y+visible.h)*view.h));
            if(right<=x||bottom<=y)continue;
            gs_set_viewport(x,y,right-x,bottom-y);
            gs_ortho(float((x-view.x)/view.w*canvasW),float((right-view.x)/view.w*canvasW),
                     float((y-view.y)/view.h*canvasH),float((bottom-view.y)/view.h*canvasH),-100,100);
            gs_matrix_identity();
            const float maxW=float(r.w*canvasW), maxH=float(r.h*canvasH);
            const float scale=std::min(maxW/w,maxH/h);
            gs_matrix_push();
            gs_matrix_translate3f(float(r.x*canvasW)+(maxW-w*scale)/2,
                                  float(r.y*canvasH)+(maxH-h*scale)/2,0);
            gs_matrix_scale3f(scale,scale,1);
            obs_source_video_render(l.source.get());
            gs_matrix_pop();
        }
        // Preview-only selection frame, in device pixels. No OBS scene changes.
        if(selected>=0&&size_t(selected)<layers.size()){
            auto r=clipcore::visible_rect(layers[size_t(selected)].transform);
            gs_set_viewport(int(view.x),int(view.y),int(view.w),int(view.h));
            gs_ortho(0,float(view.w),0,float(view.h),-100,100);
            gs_matrix_identity();
            auto* effect=obs_get_base_effect(OBS_EFFECT_SOLID);
            if(effect){
                struct vec4 color;
                if(cropMode)vec4_set(&color,0.2f,0.95f,0.6f,1.0f);
                else vec4_set(&color,0.25f,0.65f,1.0f,1.0f);
                gs_effect_set_vec4(gs_effect_get_param_by_name(effect,"color"),&color);
                float x=float(r.x*view.w),y=float(r.y*view.h),w=float(r.w*view.w),h=float(r.h*view.h);
                float d=std::max(2.0f,float(view.w/200)),g=std::max(7.0f,float(view.w/55));
                box(effect,x,y,w,d);box(effect,x,y+h-d,w,d);
                box(effect,x,y,d,h);box(effect,x+w-d,y,d,h);
                for(int iy=0;iy<=2;++iy)for(int ix=0;ix<=2;++ix){
                    if(ix==1&&iy==1)continue;
                    if(!cropMode&&(ix==1||iy==1))continue;
                    box(effect,x+w*ix/2-g/2,y+h*iy/2-g/2,g,g);
                }
            }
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
    static unsigned grip(clipcore::Rect r,double x,double y,double tw,double th,bool crop){
        using namespace clipcore;
        unsigned h=std::abs(x-r.x)<=tw?Left:std::abs(x-r.x-r.w)<=tw?Right:0;
        unsigned v=std::abs(y-r.y)<=th?Top:std::abs(y-r.y-r.h)<=th?Bottom:0;
        if(h&&v)return h|v;
        if(crop&&h&&std::abs(y-r.y-r.h/2)<=th)return h;
        if(crop&&v&&std::abs(x-r.x-r.w/2)<=tw)return v;
        return 0;
    }
    bool beginDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!display_)return false;
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        double x=(e->position().x()-v.x)/v.w,y=(e->position().y()-v.y)/v.h;
        int hit=-1,previous;
        unsigned edges=0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            previous=selected_;
            if(selected_>=0&&size_t(selected_)<layers_.size()){
                auto r=clipcore::visible_rect(layers_[size_t(selected_)].transform);
                edges=grip(r,x,y,10/v.w,10/v.h,cropMode_);
                if(edges||r.contains(x,y))hit=selected_;
            }
            if(hit<0)for(int i=int(layers_.size())-1;i>=0;--i)
                if(clipcore::visible_rect(layers_[size_t(i)].transform).contains(x,y)){hit=i;break;}
            selected_=hit;
            if(hit>=0){dragOriginal_=layers_[size_t(hit)].transform;dragCrop_=cropMode_&&edges;}
        }
        if(hit!=previous&&selectionChanged_)selectionChanged_(hit);
        if(hit<0)return false;
        dragEdges_=edges;
        dragStart_=e->position();
        dragging_=true;
        e->accept();
        return true;
    }
    bool continueDrag(QMouseEvent* e){
        if(!dragging_)return false;
        if(!(e->buttons()&Qt::LeftButton)){dragging_=false;if(changed_)changed_();return false;}
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        const auto delta=e->position()-dragStart_;
        const double dx=delta.x()/v.w,dy=delta.y()/v.h;
        std::lock_guard<std::mutex> lock(mutex_);
        if(selected_>=0&&size_t(selected_)<layers_.size()){
            auto t=dragEdges_?(dragCrop_?clipcore::crop_edges(dragOriginal_,dragEdges_,dx,dy):
                clipcore::resize_corner(dragOriginal_,dragEdges_,dx,dy)):
                clipcore::move_transform(dragOriginal_,dx,dy);
            layers_[size_t(selected_)].transform=t;
        }
        e->accept();return true;
    }
    bool endDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!dragging_)return false;
        dragging_=false;
        if(changed_)changed_();
        e->accept();return true;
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
    void select(int row){std::lock_guard<std::mutex> lock(mutex_);selected_=row;dragging_=false;}
    void setChangedHandler(std::function<void()> f){changed_=std::move(f);}
    void setCropMode(bool on){std::lock_guard<std::mutex> lock(mutex_);cropMode_=on;dragging_=false;}
    clipcore::Transform transform(int i) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return i>=0&&size_t(i)<layers_.size()?layers_[size_t(i)].transform:clipcore::Transform{};
    }
    void setTransform(int i,const clipcore::Transform& t){
        if(!clipcore::valid_transform(t))return;
        std::lock_guard<std::mutex> lock(mutex_);
        if(i>=0&&size_t(i)<layers_.size())layers_[size_t(i)].transform=t;
    }
    void resetCrop(){
        {std::lock_guard<std::mutex> lock(mutex_);
         if(selected_<0||size_t(selected_)>=layers_.size())return;
         layers_[size_t(selected_)].transform.crop={};}
        if(changed_)changed_();
    }
    bool add(const QString& uuid){
        auto s=acquire(uuid);if(!s||!(obs_source_get_output_flags(s.get())&OBS_SOURCE_VIDEO))return false;
        uint32_t w=obs_source_get_width(s.get()),h=obs_source_get_height(s.get());
        {std::lock_guard<std::mutex> lock(mutex_);
         if(std::any_of(layers_.begin(),layers_.end(),[&](const Layer& l){return l.uuid==uuid;}))return false;
         auto r=clipcore::initial_layer(h?double(w)/h:16.0/9.0,layers_.size());
         layers_.push_back({s,uuid,{r,{}}});}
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
        {std::lock_guard<std::mutex> lock(mutex_);
        if(selected_<0||size_t(selected_)>=layers_.size())return;
        auto& t=layers_[size_t(selected_)].transform;
        auto v=clipcore::visible_rect(t);
        t=clipcore::move_transform(clipcore::scale_transform(t,factor,v.x+v.w/2,v.y+v.h/2),0,0);}
        if(changed_)changed_();
    }
};
