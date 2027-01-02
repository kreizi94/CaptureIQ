#pragma once
#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <QWidget>
#include <QSizePolicy>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QResizeEvent>
#include <QTimer>
#include <QMetaObject>
#include <QImage>
#include <QPainter>
#include <chrono>
#include <array>
#include <utility>
#include <QString>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>
#include <algorithm>
#include <atomic>
#include <cmath>
#include "../src/layout_geometry.hpp"
#include "../src/layer_order.hpp"
#include "../src/preview_timing.hpp"
#include "../src/preview_reuse.hpp"

class VideoCanvas final : public QWidget {
public:
    using Source = std::shared_ptr<obs_source_t>;
    struct Layer { Source source; QString uuid; clipcore::Transform transform; bool visible{true}; bool locked{}; };
    struct Snapshot { std::vector<Layer> layers; clipcore::CanvasSize size; std::shared_ptr<clipcore::PreviewReuse> previewReuse; };
private:
    mutable std::mutex mutex_;
    std::vector<Layer> layers_;
    const std::shared_ptr<clipcore::PreviewReuse> previewReuse_=std::make_shared<clipcore::PreviewReuse>();
    // Never attach a native swapchain to the dock: Qt composites a bounded
    // preview image like any other widget, including while docking/tabbing.
    clipcore::CanvasSize canvasSize_{};
    bool rendering_{};
    gs_texrender_t* target_{};
    struct Stage { gs_stagesurf_t* surface{};bool pending{};uint64_t time{}; };
    std::array<Stage,2> staging_{};
    size_t nextStage_{};
    clipcore::PreviewFrameGate frameGate_;
    mutable std::mutex frameMutex_;
    QImage latestFrame_;
    uint64_t frameSerial_{},latestFrameTime_{};
    std::atomic_bool repaintQueued_{false};
    uint64_t lastPaintedSerial_{},logBaseSerial_{},paintedFrames_{};
    std::atomic_uint64_t reusedFrames_{0},directFrames_{0};
    std::chrono::steady_clock::time_point logStart_{};
    static constexpr uint32_t previewW=540,previewH=960;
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
    void startRendering(){
        if(!enabled_||rendering_||!isVisible())return;
        setShowing(true);
        rendering_=true;
        frameGate_.reset();nextStage_=0;
        {std::lock_guard<std::mutex> lock(frameMutex_);lastPaintedSerial_=logBaseSerial_=frameSerial_;}
        paintedFrames_=0;reusedFrames_=0;directFrames_=0;logStart_=std::chrono::steady_clock::now();
        obs_add_main_rendered_callback(&VideoCanvas::renderPreview,this);
        update();
    }
    void stopRendering(){
        if(rendering_){
            // OBS waits for an in-flight callback before returning from removal.
            obs_remove_main_rendered_callback(&VideoCanvas::renderPreview,this);
            rendering_=false;
        }
        if(target_||std::any_of(staging_.begin(),staging_.end(),[](const Stage& slot){return slot.surface!=nullptr;})){
            obs_enter_graphics();
            for(auto& slot:staging_){if(slot.surface)gs_stagesurface_destroy(slot.surface);slot={};}
            if(target_)gs_texrender_destroy(target_);
            obs_leave_graphics();
            target_=nullptr;
        }
        nextStage_=0;
        {std::lock_guard<std::mutex> lock(frameMutex_);latestFrame_=QImage();}
        setShowing(false);
        dragging_=false;cropDragging_=false;clearGuides();
        update();
    }
    static void renderPreview(void* param){
        auto* self=static_cast<VideoCanvas*>(param);
        // One preview per OBS tick (even with several video mixes), up to 60fps.
        const auto frame=obs_get_video_frame_time();
        auto* current=gs_get_render_target();
        // Only sample the exact target marked by our own composition during
        // this OBS tick. Never retain or dereference a past GPU texture.
        const auto candidate=self->previewReuse_->choose(frame,current,true);
        if(candidate==clipcore::PreviewPath::Wait)return;
        bool reuse=false;
        if(candidate==clipcore::PreviewPath::Reuse&&gs_get_color_space()==GS_CS_SRGB){
            const auto format=gs_texture_get_color_format(current);
            reuse=(format==GS_RGBA||format==GS_BGRA||format==GS_BGRX)&&
                uint64_t(gs_texture_get_width(current))*16==uint64_t(gs_texture_get_height(current))*9;
        }
        if(!self->frameGate_.accept(frame))return;
        if(!self->target_)self->target_=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
        auto& slot=self->staging_[self->nextStage_];
        self->nextStage_=(self->nextStage_+1)%self->staging_.size();
        if(!slot.surface)slot.surface=gs_stagesurface_create(previewW,previewH,GS_BGRA);
        if(!self->target_||!slot.surface)return;
        // Alternate two staging buffers so the GPU has two ticks to complete
        // readback rather than synchronizing on the immediately preceding draw.
        if(slot.pending){
            uint8_t* pixels=nullptr;uint32_t stride=0;
            if(!gs_stagesurface_map(slot.surface,&pixels,&stride))return;
            if(pixels&&stride>=previewW*4){
                const QImage view(pixels,int(previewW),int(previewH),int(stride),QImage::Format_RGB32);
                auto image=view.copy();
                if(!image.isNull()){
                    {
                        std::lock_guard<std::mutex> lock(self->frameMutex_);
                        self->latestFrame_=std::move(image);
                        ++self->frameSerial_;self->latestFrameTime_=slot.time;
                    }
                    // Deliver the newest frame immediately; never queue
                    // a backlog of GUI paint requests or retain old frames.
                    if(!self->repaintQueued_.exchange(true)){
                        QMetaObject::invokeMethod(self,[self]{
                            self->repaintQueued_=false;
                            if(self->rendering_)self->update();
                        },Qt::QueuedConnection);
                    }
                }
            }
            gs_stagesurface_unmap(slot.surface);
            slot.pending=false;
        }
        gs_texrender_reset(self->target_);
        if(!gs_texrender_begin(self->target_,previewW,previewH))return;
        const bool oldSrgb=gs_framebuffer_srgb_enabled();
        const bool oldLinear=gs_set_linear_srgb(false);
        gs_enable_framebuffer_srgb(false);
        gs_blend_state_push();
        gs_reset_blend_state();
        struct vec4 clear;
        vec4_set(&clear,0,0,0,1);
        gs_clear(GS_CLEAR_COLOR,&clear,1.0f,0);
        if(reuse){
            gs_ortho(0.0f,float(previewW),0.0f,float(previewH),-100.0f,100.0f);
            gs_matrix_identity();
            gs_enable_blending(false);
            auto* effect=obs_get_base_effect(OBS_EFFECT_DEFAULT);
            gs_effect_set_texture(gs_effect_get_param_by_name(effect,"image"),current);
            while(gs_effect_loop(effect,"Draw"))gs_draw_sprite(current,0,previewW,previewH);
            ++self->reusedFrames_;
        }else{
            draw(self,previewW,previewH);
            ++self->directFrames_;
        }
        gs_blend_state_pop();
        gs_enable_framebuffer_srgb(oldSrgb);
        gs_set_linear_srgb(oldLinear);
        gs_texrender_end(self->target_);
        if(auto* texture=gs_texrender_get_texture(self->target_)){
            gs_stage_texture(slot.surface,texture);
            slot.pending=true;slot.time=frame;
        }
    }
    static void draw(VideoCanvas* self,uint32_t cx,uint32_t cy){
        drawSnapshot(self->snapshot(),cx,cy);
    }
public:
    // GUI-side diagnostic: share the existing immutable CPU preview image.
    // Never block the graphics thread or request another readback.
    bool tryAnalysisSample(uint64_t& serial,QImage& image,uint64_t& time)const{
        std::unique_lock<std::mutex> lock(frameMutex_,std::try_to_lock);
        if(!lock||latestFrame_.isNull()||serial==frameSerial_)return false;
        serial=frameSerial_;image=latestFrame_;time=latestFrameTime_;return true;
    }
    Snapshot snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return {layers_,canvasSize_,previewReuse_};
    }
    static void drawSnapshot(const Snapshot& snapshot,uint32_t cx,uint32_t cy){
        const auto& layers=snapshot.layers;
        const auto size=snapshot.size;
        const float canvasW=float(size.width),canvasH=float(size.height);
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
        gs_matrix_pop();gs_projection_pop();gs_viewport_pop();
    }
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter painter(this);
        painter.fillRect(rect(),QColor(23,25,29));
        const auto v=clipcore::viewport(width(),height(),ratio);
        if(v.w<1||v.h<1)return;
        const QRectF viewport(v.x,v.y,v.w,v.h);
        painter.fillRect(viewport,Qt::black);
        QImage image;uint64_t serial=0;
        {std::lock_guard<std::mutex> lock(frameMutex_);image=latestFrame_;serial=frameSerial_;}
        if(!image.isNull()){
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(viewport,image);
            if(rendering_&&serial!=lastPaintedSerial_){
                lastPaintedSerial_=serial;++paintedFrames_;
                const auto now=std::chrono::steady_clock::now();
                const double elapsed=std::chrono::duration<double>(now-logStart_).count();
                if(elapsed>=5.0){
                    blog(LOG_INFO,"[CaptureIQ Shorts] Preview FPS: %.1f displayed / %.1f rendered (OBS %.1f); paths: %llu reused, %llu direct",
                        double(paintedFrames_)/elapsed,double(serial-logBaseSerial_)/elapsed,obs_get_active_fps(),
                        static_cast<unsigned long long>(reusedFrames_.exchange(0)),static_cast<unsigned long long>(directFrames_.exchange(0)));
                    logStart_=now;logBaseSerial_=serial;paintedFrames_=0;
                }
            }
        }
        painter.setClipRect(viewport);
        clipcore::Rect r;bool locked=false,selected=false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(selected_>=0&&size_t(selected_)<layers_.size()){
                const auto& l=layers_[size_t(selected_)];
                if(l.visible){r=clipcore::visible_rect(l.transform);locked=l.locked;selected=true;}
            }
        }
        if(!selected)return;
        const auto clipped=clipcore::intersection(r,{0,0,1,1});
        auto color=locked?QColor(166,166,166):cropDragging_?QColor(51,242,153):QColor(64,166,255);
        painter.setPen(QPen(color,2));
        if(clipped.w>0&&clipped.h>0){
            painter.drawRect(QRectF(v.x+clipped.x*v.w,v.y+clipped.y*v.h,clipped.w*v.w,clipped.h*v.h));
            if(!locked){
                painter.setPen(Qt::NoPen);painter.setBrush(color);
                for(auto edges:clipcore::grips){
                    const auto h=clipcore::handle(r,edges,marginX,marginY);
                    painter.drawRect(QRectF(v.x+h.x*v.w-4,v.y+h.y*v.h-4,8,8));
                }
            }
        }
        const int sx=snapX_.load(),sy=snapY_.load();
        painter.setPen(QPen(QColor(250,191,64),1));
        if(sx>=0){double x=v.x+v.w*sx/2;painter.drawLine(QPointF(x,v.y),QPointF(x,v.y+v.h));}
        if(sy>=0){double y=v.y+v.h*sy/2;painter.drawLine(QPointF(v.x,y),QPointF(v.x+v.w,y));}
    }
    void showEvent(QShowEvent* e) override{
        QWidget::showEvent(e);
        startRendering();
    }
    void hideEvent(QHideEvent* e) override{
        stopRendering();QWidget::hideEvent(e);
    }
    bool beginDrag(QMouseEvent* e){
        if(!rendering_||(e->button()!=Qt::LeftButton&&e->button()!=Qt::RightButton))return false;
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
        update();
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
        update();e->accept();return true;
    }
    bool endDrag(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton||!dragging_)return false;
        dragging_=false;cropDragging_=false;clearGuides();
        if(changed_)changed_();
        update();e->accept();return true;
    }
    void keyPressEvent(QKeyEvent* e) override{
        int dx=0,dy=0;
        const int step=(e->modifiers()&Qt::ShiftModifier)?10:1;
        switch(e->key()){
            case Qt::Key_Left:dx=-step;break;
            case Qt::Key_Right:dx=step;break;
            case Qt::Key_Up:dy=-step;break;
            case Qt::Key_Down:dy=step;break;
            default:QWidget::keyPressEvent(e);return;
        }
        bool moved=false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(!dragging_&&selected_>=0&&size_t(selected_)<layers_.size()){
                auto& l=layers_[size_t(selected_)];
                if(l.visible&&!l.locked){
                    auto t=clipcore::nudge_transform(l.transform,dx,dy,canvasSize_);
                    if(clipcore::valid_transform(t)){l.transform=t;moved=true;}
                }
            }
        }
        if(moved){update();if(changed_)changed_();}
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
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    ~VideoCanvas() override{shutdown();}
    void setPreview(bool on){enabled_=on;if(on)startRendering();else stopRendering();}
    void shutdown(){enabled_=false;stopRendering();std::lock_guard<std::mutex> lock(mutex_);layers_.clear();}
    clipcore::CanvasSize canvasSize() const{
        std::lock_guard<std::mutex> lock(mutex_);return canvasSize_;
    }
    void setCanvasSize(clipcore::CanvasSize size){
        if(!clipcore::valid_canvas_size(size))return;
        std::lock_guard<std::mutex> lock(mutex_);canvasSize_=size;
    }
    void setSelectionHandler(std::function<void(int)> f){selectionChanged_=std::move(f);}
    void select(int row){std::lock_guard<std::mutex> lock(mutex_);selected_=row;dragging_=false;cropDragging_=false;clearGuides();update();}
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
    bool reorder(const std::vector<QString>& backToFront){
        std::lock_guard<std::mutex> lock(mutex_);
        if(!clipcore::reorder_layers(layers_,backToFront,[](const auto& l){return l.uuid;}))return false;
        selected_=-1;dragging_=false;cropDragging_=false;clearGuides();update();
        return true;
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

