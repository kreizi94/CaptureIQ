#include "vision_ocr.hpp"
#import <Vision/Vision.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>

namespace captureiq {
OcrResult recognizeHud(const QImage& source){
    if(source.isNull())return {};
    // RGB32 is BGRA byte order on Apple Silicon. Detach on this worker,
    // never mutate a preview image still owned by Qt's paint path.
    auto image=source.format()==QImage::Format_RGB32?source:source.convertToFormat(QImage::Format_RGB32);
    if(image.isNull())return {};
    @autoreleasepool {
        CVPixelBufferRef frame=nullptr;
        const auto status=CVPixelBufferCreateWithBytes(kCFAllocatorDefault,
            size_t(image.width()),size_t(image.height()),kCVPixelFormatType_32BGRA,
            image.bits(),size_t(image.bytesPerLine()),nullptr,nullptr,nullptr,&frame);
        if(status!=kCVReturnSuccess||!frame)return {false,{},"CVPixelBufferCreateWithBytes: "+std::to_string(status)};
        OcrResult result;
        @try {
            VNRecognizeTextRequest* request=[[VNRecognizeTextRequest alloc] init];
            request.recognitionLevel=VNRequestTextRecognitionLevelFast;
            request.usesLanguageCorrection=NO;
            request.recognitionLanguages=@[@"en-US",@"de-DE"];
            request.minimumTextHeight=0.012f;
            VNImageRequestHandler* handler=[[VNImageRequestHandler alloc] initWithCVPixelBuffer:frame options:@{}];
            NSError* error=nil;
            result.ok=[handler performRequests:@[request] error:&error];
            if(!result.ok&&error)result.error=error.localizedDescription.UTF8String?:"Vision request failed";
            if(result.ok){
                for(VNRecognizedTextObservation* observation in request.results){
                    VNRecognizedText* top=[[observation topCandidates:1] firstObject];
                    if(top.confidence>=0.5f&&top.string.UTF8String){
                        result.lines.emplace_back(top.string.UTF8String);
                        const CGRect b=observation.boundingBox;
                        result.boxes.push_back({top.string.UTF8String,b.origin.x,1.0-b.origin.y-b.size.height,b.size.width,b.size.height});
                    }
                }
            }
        } @catch(NSException* exception) {
            result={};result.error=exception.reason.UTF8String?:"Vision exception";
        }
        CVPixelBufferRelease(frame);
        return result;
    }
}
}
