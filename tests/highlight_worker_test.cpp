// The platform OCR engine is deliberately stubbed to test worker ownership,
// bounded admission and stop/restart without invoking Apple Vision.
#ifdef __APPLE__
#include "../native/highlight_worker.hpp"
#include <QCoreApplication>
#include <atomic>
#include <cassert>
namespace captureiq {
std::atomic<bool> entered{false}, releaseOcr{false}, failOcr{false};
OcrResult recognizeHud(const QImage&){
    entered=true;
    while(!releaseOcr)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if(failOcr)return {false,{},"test failure"};
    return {true,{"ELIMINATED"},{}};
}
}
template<typename F> void waitFor(F f){
    for(int i=0;i<2000&&!f();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(f());
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    using namespace captureiq;
    HighlightWorker worker;
    QImage image(20,20,QImage::Format_RGB32);image.fill(0xff000000);
    assert(worker.start());assert(worker.submit(image,1000000000));
    waitFor([]{return entered.load();});
    assert(!worker.submit(image,2000000000));
    releaseOcr=true;
    waitFor([&]{return worker.stats().samples==1;});
    auto stats=worker.stats();assert(stats.skipped==1&&stats.markers==1);
    worker.stop();
    failOcr=true;assert(worker.start());assert(worker.submit(image,3000000000));
    waitFor([&]{return worker.stats().samples==1;});
    stats=worker.stats();assert(stats.consecutiveErrors==1&&stats.markers==0&&stats.lastError=="test failure");
    worker.stop();
}
#else
int main(){}
#endif
