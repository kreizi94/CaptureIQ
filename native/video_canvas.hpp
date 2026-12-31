#pragma once
#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <QWidget>
#include <QSizePolicy>
#include <QWindow>
#include <QScreen>
#include <QMouseEvent>
#include <QKeyEvent>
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
#include <atomic>
#include <cmath>
#include "../src/layout_geometry.hpp"

class VideoCanvas final : public QWidget {
    using Source = std::shared_ptr<obs_source_t>;
    struct Layer { Source source; QString uuid; clipcore::Transform transform; bool visible{true}; bool locked{}; };
    mutable std::mutex mutex_;
    std::vector<Layer> layers_;
    obs_display_t* display_{};
    bool enabled_{};
    bool showing_{};
    int selected_{-1};
    bool dragging_{};
    unsigned dragEdges_{};
    bool dragCrop_{};
    bool dragFree_{};
    std::atomic_bool cropDragging_{false};
    std::atomic<int> snapX_{-1},snapY_{-1};
    void clearGuides(){snapX_=-1;snapY_=-1;}
    QPointF dragStart_;
    clipcore::Transform dragOriginal_;
    std::function<void()> changed_;
    std::function<void(int)> selectionChanged_;
    std::function<void(int,QPoint)> contextRequested_;
    static constexpr double marginX=.018,marginY=.010125;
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
        {std::lock_guard<std::mutex> lock(mutex_);for(const auto& l:layers_)if(l.visible)refs.push_back(l.source);}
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
        dragging_=false;cropDragging_=false;clearGuides();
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
        {std::lock_guard<std::mutex> lock(self->mutex_);layers=self->layers_;selected=self->selected_;cropMode=self->cropDragging_.load();}
        auto view=clipcore::viewport(cx,cy,ratio);
        if(view.w<1||view.h<1)return;
        gs_viewport_push();gs_projection_push();gs_matrix_push();
        for(const auto& l:layers) {
            if(!l.visible)continue;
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
            if(l.transform.stretch){
                gs_matrix_translate3f(float(r.x*canvasW),float(r.y*canvasH),0);
                gs_matrix_scale3f(maxW/w,maxH/h,1);
            }else{
                gs_matrix_translate3f(float(r.x*canvasW)+(maxW-w*scale)/2,
                                      float(r.y*canvasH)+(maxH-h*scale)/2,0);
                gs_matrix_scale3f(scale,scale,1);
            }
            obs_source_video_render(l.source.get());
            gs_matrix_pop();
        }
        // Preview-only selection frame, in device pixels. No OBS scene changes.
        if(selected>=0&&size_t(selected)<layers.size()&&layers[size_t(selected)].visible){
            auto r=clipcore::visible_rect(layers[size_t(selected)].transform);
            gs_set_viewport(int(view.x),int(view.y),int(view.w),int(view.h));
            gs_ortho(0,float(view.w),0,float(view.h),-100,100);
            gs_matrix_identity();
            auto* effect=obs_get_base_effect(OBS_EFFECT_SOLID);
            if(effect){
                struct vec4 color;
                if(layers[size_t(selected)].locked)vec4_set(&color,0.65f,0.65f,0.65f,1.0f);
                else if(cropMode)vec4_set(&color,0.2f,0.95f,0.6f,1.0f);
                else vec4_set(&color,0.25f,0.65f,1.0f,1.0f);
                gs_effect_set_vec4(gs_effect_get_param_by_name(effect,"color"),&color);
                const auto clipped=clipcore::intersection(r,{0,0,1,1});
                float x=float(clipped.x*view.w),y=float(clipped.y*view.h),w=float(clipped.w*view.w),h=float(clipped.h*view.h);
                float d=std::max(2.0f,float(view.w/200)),g=std::max(8.0f,float(view.w/45));
                if(w>0&&h>0){
                    box(effect,x,y,w,std::min(d,h));box(effect,x,y+std::max(0.f,h-d),w,std::min(d,h));
                    box(effect,x,y,std::min(d,w),h);box(effect,x+std::max(0.f,w-d),y,std::min(d,w),h);
                    if(!layers[size_t(selected)].locked)for(auto edges:clipcore::grips){
                        auto p=clipcore::handle(r,edges,marginX,marginY);
                        box(effect,float(p.x*view.w-g/2),float(p.y*view.h-g/2),g,g);
                    }
                }
                const int sx=self->snapX_.load(),sy=self->snapY_.load();
                if((sx>=0||sy>=0)&&view.w>=2&&view.h>=2){
                    vec4_set(&color,0.98f,0.75f,0.25f,0.9f);
                    gs_effect_set_vec4(gs_effect_get_param_by_name(effect,"color"),&color);
                    const float line=std::max(1.0f,d/2);
                    if(sx>=0)box(effect,std::clamp(float(view.w*sx/2)-line/2,0.f,float(view.w)-line),0,line,float(view.h));
                    if(sy>=0)box(effect,0,std::clamp(float(view.h*sy/2)-line/2,0.f,float(view.h)-line),float(view.w),line);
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
    bool beginDrag(QMouseEvent* e){
        if(!display_||(e->button()!=Qt::LeftButton&&e->button()!=Qt::RightButton))return false;
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        double x=(e->position().x()-v.x)/v.w,y=(e->position().y()-v.y)/v.h;
        int hit=-1,previous;bool locked=false;
        unsigned edges=0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            previous=selected_;
            if(e->button()==Qt::LeftButton&&selected_>=0&&size_t(selected_)<layers_.size()){
                const auto& layer=layers_[size_t(selected_)];
                if(layer.visible){
                    auto r=clipcore::visible_rect(layer.transform);
                    if(!layer.locked)edges=clipcore::pick_grip(r,x,y,10/v.w,10/v.h,marginX,marginY);
                    if(edges)hit=selected_; // Grips first, otherwise the topmost visible source.
                }
            }
            if(hit<0)for(int i=int(layers_.size())-1;i>=0;--i)
                if(layers_[size_t(i)].visible&&clipcore::visible_rect(layers_[size_t(i)].transform).contains(x,y)){hit=i;break;}
            selected_=hit;
            if(hit>=0){dragOriginal_=layers_[size_t(hit)].transform;locked=layers_[size_t(hit)].locked;}
        }
        if(hit!=previous&&selectionChanged_)selectionChanged_(hit);
        if(e->button()==Qt::RightButton){
            if(hit>=0&&contextRequested_){
                const auto pos=e->globalPosition().toPoint();
                QTimer::singleShot(0,this,[this,hit,pos]{if(contextRequested_)contextRequested_(hit,pos);});
            }
            e->accept();return true;
        }
        if(hit<0)return false;
        setFocus(Qt::MouseFocusReason);
        clearGuides();
        if(!locked){
            dragEdges_=edges;
            dragStart_=e->position();
            dragCrop_=edges&&(e->modifiers()&Qt::AltModifier);
            dragFree_=edges&&(e->modifiers()&Qt::ShiftModifier);
            dragging_=true;cropDragging_=dragCrop_;
        }
        e->accept();return true;
    }
    bool continueDrag(QMouseEvent* e){
        if(!dragging_)return false;
        if(!(e->buttons()&Qt::LeftButton)){dragging_=false;cropDragging_=false;clearGuides();if(changed_)changed_();return false;}
        const auto v=clipcore::viewport(width(),height());
        if(v.w<=0||v.h<=0)return false;
        const auto delta=e->position()-dragStart_;
        const double dx=delta.x()/v.w,dy=delta.y()/v.h;
        double cropDx=dx,cropDy=dy;
        if(dragCrop_){
            const auto r=clipcore::visible_rect(dragOriginal_);
            if(dragEdges_&clipcore::Left)cropDx+=std::max(0.0,-r.x);
            if(dragEdges_&clipcore::Right)cropDx+=std::min(0.0,1-r.x-r.w);
            if(dragEdges_&clipcore::Top)cropDy+=std::max(0.0,-r.y);
            if(dragEdges_&clipcore::Bottom)cropDy+=std::min(0.0,1-r.y-r.h);
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if(selected_>=0&&size_t(selected_)<layers_.size()){
            clipcore::Transform t;
            if(dragEdges_){
                clearGuides();
                t=dragCrop_?clipcore::crop_edges(dragOriginal_,dragEdges_,cropDx,cropDy):
                    clipcore::resize_grip(dragOriginal_,dragEdges_,dx,dy,dragFree_);
            }else{
                const bool bypass=e->modifiers().testFlag(Qt::ControlModifier);
                const auto snapped=clipcore::snap_move(dragOriginal_,dx,dy,bypass?0:std::min(.05,8/v.w),bypass?0:std::min(.05,8/v.h));
                t=snapped.transform;snapX_=snapped.x;snapY_=snapped.y;
            }
            if(clipcore::valid_transform(t))layers_[size_t(selected_)].transform=t;
        }
        e->accept();return true;
    }
    bool endDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!dragging_)return false;
        dragging_=false;cropDragging_=false;clearGuides();
        if(changed_)changed_();
        e->accept();return true;
    }
    void keyPressEvent(QKeyEvent* e) override{
        double dx=0,dy=0;
        const double step=(e->modifiers()&Qt::ShiftModifier)?10:1;
        switch(e->key()){
            case Qt::Key_Left:dx=-step/1080;break;
            case Qt::Key_Right:dx=step/1080;break;
            case Qt::Key_Up:dy=-step/1920;break;
            case Qt::Key_Down:dy=step/1920;break;
            default:QWidget::keyPressEvent(e);return;
        }
        bool moved=false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(!dragging_&&selected_>=0&&size_t(selected_)<layers_.size()){
                auto& l=layers_[size_t(selected_)];
                if(l.visible&&!l.locked){
                    auto t=clipcore::move_transform(l.transform,dx,dy);
                    if(clipcore::valid_transform(t)){l.transform=t;moved=true;}
                }
            }
        }
        if(moved&&changed_)changed_();
        e->accept();
    }
    void mousePressEvent(QMouseEvent* e) override{if(!beginDrag(e))QWidget::mousePressEvent(e);}
    void mouseMoveEvent(QMouseEvent* e) override{if(!continueDrag(e))QWidget::mouseMoveEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e) override{if(!endDrag(e))QWidget::mouseReleaseEvent(e);}
public:
    explicit VideoCanvas(QWidget* parent=nullptr):QWidget(parent){
        setMinimumSize(1,1);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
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
    void select(int row){std::lock_guard<std::mutex> lock(mutex_);selected_=row;dragging_=false;cropDragging_=false;clearGuides();}
    void setChangedHandler(std::function<void()> f){changed_=std::move(f);}
    void setContextHandler(std::function<void(int,QPoint)> f){contextRequested_=std::move(f);}
    bool layerVisible(int i)const{std::lock_guard<std::mutex> lock(mutex_);return i>=0&&size_t(i)<layers_.size()&&layers_[size_t(i)].visible;}
    bool layerLocked(int i)const{std::lock_guard<std::mutex> lock(mutex_);return i>=0&&size_t(i)<layers_.size()&&layers_[size_t(i)].locked;}
    void setLayerLocked(int i,bool locked){std::lock_guard<std::mutex> lock(mutex_);if(i>=0&&size_t(i)<layers_.size())layers_[size_t(i)].locked=locked;dragging_=false;cropDragging_=false;clearGuides();}
    void setLayerVisible(int i,bool visible){
        Source source;
        {std::lock_guard<std::mutex> lock(mutex_);
         if(i<0||size_t(i)>=layers_.size()||layers_[size_t(i)].visible==visible)return;
         auto& l=layers_[size_t(i)];l.visible=visible;source=l.source;}
        if(showing_){if(visible)obs_source_inc_showing(source.get());else obs_source_dec_showing(source.get());}
    }
    double sourceAspect(int i)const{
        Source source;
        {std::lock_guard<std::mutex> lock(mutex_);if(i<0||size_t(i)>=layers_.size())return 16.0/9.0;source=layers_[size_t(i)].source;}
        const auto w=obs_source_get_width(source.get()),h=obs_source_get_height(source.get());
        return w&&h?double(w)/h:16.0/9.0;
    }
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
        Source old;bool wasVisible=false;
        {std::lock_guard<std::mutex> lock(mutex_);
         if(i<0||static_cast<size_t>(i)>=layers_.size())return;
         old=layers_[static_cast<size_t>(i)].source;wasVisible=layers_[static_cast<size_t>(i)].visible;
         layers_.erase(layers_.begin()+i);}
        if(showing_&&wasVisible)obs_source_dec_showing(old.get());
        select(-1);
    }
    bool moveLayer(int from,int to){
        std::lock_guard<std::mutex> lock(mutex_);
        if(from<0||to<0||static_cast<size_t>(from)>=layers_.size()||static_cast<size_t>(to)>=layers_.size())return false;
        std::swap(layers_[static_cast<size_t>(from)],layers_[static_cast<size_t>(to)]);
        selected_=to;dragging_=false;cropDragging_=false;clearGuides();return true;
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
