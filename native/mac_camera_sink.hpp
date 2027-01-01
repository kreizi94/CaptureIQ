#pragma once
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreMediaIO/CMIOHardware.h>
#include <CoreVideo/CoreVideo.h>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace captureiq {
// A producer for the already installed OBS Camera Extension. No installation,
// replacement, signing or configuration changes to the OBS system extension.
class MacCameraSink {
    CMIODeviceID device_{};
    CMIOStreamID stream_{};
    CMSimpleQueueRef queue_{};
    CVPixelBufferPoolRef pool_{};
    CMVideoFormatDescriptionRef format_{};
    std::mutex mutex_;
    bool running_{};
    uint32_t width_{},height_{},fpsNum_{},fpsDen_{};
    static CMIOObjectPropertyAddress address(UInt32 selector){
        return {selector,kCMIOObjectPropertyScopeGlobal,kCMIOObjectPropertyElementMain};
    }
    template<class T> static std::vector<T> propertyArray(CMIOObjectID object,UInt32 selector){
        auto a=address(selector);UInt32 size=0,used=0;
        if(CMIOObjectGetPropertyDataSize(object,&a,0,nullptr,&size)!=noErr||!size||size%sizeof(T))return {};
        std::vector<T> data(size/sizeof(T));
        if(CMIOObjectGetPropertyData(object,&a,0,nullptr,size,&used,data.data())!=noErr||used>size||used%sizeof(T))return {};
        data.resize(used/sizeof(T));return data;
    }
    static CFStringRef copyCameraUID(){
        // Read the identifier from the loaded OBS virtual-camera bundle.
        CFBundleRef bundle=CFBundleGetBundleWithIdentifier(CFSTR("com.obsproject.mac-virtualcam"));
        CFBundleRef owned=nullptr;
        if(!bundle){
            auto* plugins=CFBundleCopyBuiltInPlugInsURL(CFBundleGetMainBundle());
            if(plugins){
                auto* url=CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault,plugins,CFSTR("mac-virtualcam.plugin"),true);
                if(url){owned=CFBundleCreate(kCFAllocatorDefault,url);CFRelease(url);}
                CFRelease(plugins);
            }
            bundle=owned;
        }
        CFStringRef result=nullptr;
        if(bundle){
            auto value=CFBundleGetValueForInfoDictionaryKey(bundle,CFSTR("OBSCameraDeviceUUID"));
            if(value&&CFGetTypeID(value)==CFStringGetTypeID())result=CFStringCreateCopy(kCFAllocatorDefault,static_cast<CFStringRef>(value));
        }
        if(owned)CFRelease(owned);
        return result;
    }
    bool findDevice(){
        auto uid=copyCameraUID();if(!uid)return false;
        for(auto device:propertyArray<CMIODeviceID>(kCMIOObjectSystemObject,kCMIOHardwarePropertyDevices)){
            auto a=address(kCMIODevicePropertyDeviceUID);UInt32 used=0;CFStringRef candidate=nullptr;
            const auto code=CMIOObjectGetPropertyData(device,&a,0,nullptr,sizeof(candidate),&used,&candidate);
            if(code==noErr&&candidate){
                const bool match=CFStringCompare(candidate,uid,kCFCompareCaseInsensitive)==kCFCompareEqualTo;
                CFRelease(candidate);
                if(match){device_=device;break;}
            }
        }
        CFRelease(uid);if(!device_)return false;
        for(auto stream:propertyArray<CMIOStreamID>(device_,kCMIODevicePropertyStreams)){
            auto a=address(kCMIOStreamPropertyDirection);UInt32 used=0,direction=1;
            if(CMIOObjectGetPropertyData(stream,&a,0,nullptr,sizeof(direction),&used,&direction)==noErr&&direction==0){
                stream_=stream;return true;
            }
        }
        return false;
    }
    void closeLocked(){
        if(running_){running_=false;CMIODeviceStopStream(device_,stream_);}
        if(queue_){
            CMSimpleQueueRef unused=nullptr;
            CMIOStreamCopyBufferQueue(stream_,nullptr,nullptr,&unused);
            if(unused)CFRelease(unused);
            CFRelease(queue_);queue_=nullptr;
        }
        if(format_){CFRelease(format_);format_=nullptr;}
        if(pool_){CVPixelBufferPoolRelease(pool_);pool_=nullptr;}
        device_=0;stream_=0;
    }
    bool fail(std::string& error,const char* text){
        error=text;closeLocked();return false;
    }
public:
    ~MacCameraSink(){stop();}
    bool start(uint32_t w,uint32_t h,uint32_t fpsNum,uint32_t fpsDen,std::string& error){
        std::lock_guard<std::mutex> guard(mutex_);closeLocked();
        if(!w||!h||w%2||h%2||!fpsNum||!fpsDen)return fail(error,"Ungueltige Live-Leinwand");
        if(!findDevice())return fail(error,"OBS Virtual Camera nicht verfuegbar. OBS-Kameraerweiterung in macOS aktivieren.");
        width_=w;height_=h;fpsNum_=fpsNum;fpsDen_=fpsDen;
        const OSType pixelFormat=kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        auto width=CFNumberCreate(kCFAllocatorDefault,kCFNumberSInt32Type,&w);
        auto height=CFNumberCreate(kCFAllocatorDefault,kCFNumberSInt32Type,&h);
        auto pixel=CFNumberCreate(kCFAllocatorDefault,kCFNumberSInt32Type,&pixelFormat);
        auto surface=CFDictionaryCreate(kCFAllocatorDefault,nullptr,nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        if(!width||!height||!pixel||!surface){
            if(width)CFRelease(width);if(height)CFRelease(height);if(pixel)CFRelease(pixel);if(surface)CFRelease(surface);
            return fail(error,"CoreVideo Attribute konnten nicht erstellt werden");
        }
        const void* keys[]={kCVPixelBufferWidthKey,kCVPixelBufferHeightKey,kCVPixelBufferPixelFormatTypeKey,kCVPixelBufferIOSurfacePropertiesKey};
        const void* vals[]={width,height,pixel,surface};
        auto attributes=CFDictionaryCreate(kCFAllocatorDefault,keys,vals,4,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        const auto poolStatus=attributes?CVPixelBufferPoolCreate(kCFAllocatorDefault,nullptr,attributes,&pool_):kCVReturnError;
        if(attributes)CFRelease(attributes);CFRelease(width);CFRelease(height);CFRelease(pixel);CFRelease(surface);
        if(poolStatus!=kCVReturnSuccess||!pool_)return fail(error,"CoreVideo Puffer nicht verfuegbar");
        if(CMVideoFormatDescriptionCreate(kCFAllocatorDefault,pixelFormat,w,h,nullptr,&format_)!=noErr||!format_)
            return fail(error,"Kamera-Videoformat konnte nicht erstellt werden");
        if(CMIOStreamCopyBufferQueue(stream_,[](CMIOStreamID,void*,void*){},nullptr,&queue_)!=noErr||!queue_)
            return fail(error,"OBS-Kamera-Warteschlange konnte nicht geoeffnet werden");
        if(CMIODeviceStartStream(device_,stream_)!=noErr)
            return fail(error,"OBS-Kamera konnte nicht gestartet werden. Andere virtuelle Kamera beenden.");
        running_=true;return true;
    }
    void stop(){std::lock_guard<std::mutex> guard(mutex_);closeLocked();}
    void frame(const uint8_t* y,const uint8_t* uv,uint32_t yStride,uint32_t uvStride,uint64_t timestamp){
        std::lock_guard<std::mutex> guard(mutex_);
        if(!running_||!y||!uv||yStride<width_||uvStride<width_||CMSimpleQueueGetFullness(queue_)>=1.0f)return;
        CVPixelBufferRef buffer=nullptr;
        if(CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault,pool_,&buffer)!=kCVReturnSuccess||!buffer)return;
        if(CVPixelBufferLockBaseAddress(buffer,0)!=kCVReturnSuccess){CVPixelBufferRelease(buffer);return;}
        bool good=CVPixelBufferGetPlaneCount(buffer)==2;
        const uint8_t* src[]={y,uv};const size_t strides[]={yStride,uvStride};
        for(size_t p=0;good&&p<2;++p){
            auto* dst=static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(buffer,p));
            const auto stride=CVPixelBufferGetBytesPerRowOfPlane(buffer,p),rows=CVPixelBufferGetHeightOfPlane(buffer,p);
            if(!dst||stride<width_||rows!=(p?height_/2:height_)){good=false;break;}
            for(size_t row=0;row<rows;++row)std::memcpy(dst+row*stride,src[p]+row*strides[p],width_);
        }
        CVPixelBufferUnlockBaseAddress(buffer,0);
        if(good){
            CMSampleTimingInfo timing{CMTimeMake(fpsDen_,fpsNum_),CMTimeMake(static_cast<int64_t>(timestamp),1000000000),kCMTimeInvalid};
            CMSampleBufferRef sample=nullptr;
            if(CMSampleBufferCreateReadyWithImageBuffer(kCFAllocatorDefault,buffer,format_,&timing,&sample)==noErr&&sample){
                // On success the CoreMediaIO consumer owns the queued sample.
                if(CMSimpleQueueEnqueue(queue_,sample)!=noErr)CFRelease(sample);
            }
        }
        CVPixelBufferRelease(buffer);
    }
};
}
#endif
