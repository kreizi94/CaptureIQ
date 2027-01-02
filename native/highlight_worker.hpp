#pragma once
#include "vision_ocr.hpp"
#include "../src/highlight_detection.hpp"
#include "../src/game_profile.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>
#include <chrono>
#include <utility>
namespace captureiq {
class HighlightWorker {
public:
    struct Stats {
        uint64_t samples{},skipped{},errors{},consecutiveErrors{},markers{},lastTimestamp{},feedMarkers{},lastFeedTimestamp{};
        std::string lastError;
        uint64_t profileSamples{};
        clipcore::GameProfile observedProfile=clipcore::GameProfile::Unknown;
        double lastMs{};
        clipcore::HighlightKind lastKind=clipcore::HighlightKind::None;
    };
private:
    struct Sample {QImage image;uint64_t time{};bool profileProbe{};};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::thread thread_;
    bool stopping_=false,busy_=false,pending_=false;
    Sample sample_;
    Stats stats_;
    std::vector<std::string> names_;
    std::vector<uint64_t> marks_;
    bool markHud_{true},markFeed_{true};
    void run(){
        clipcore::PlayerFeedGate feed(names_);
        clipcore::HighlightGate gate;
        for(;;){
            Sample sample;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock,[this]{return stopping_||pending_;});
                if(stopping_)return;
                sample=std::move(sample_);pending_=false;busy_=true;
            }
            const auto start=std::chrono::steady_clock::now();
            OcrResult result;
            try{result=recognizeHud(sample.image);}catch(...){result={};}
            auto kind=result.ok&&!sample.profileProbe&&markHud_?gate.accept(sample.time,clipcore::classifyHud(result.lines)):clipcore::HighlightKind::None;
            const auto feedCount=result.ok&&!sample.profileProbe&&markFeed_?feed.accept(sample.time,result.boxes):0;
            const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                busy_=false;++stats_.samples;stats_.lastMs=ms;
                if(!result.ok){++stats_.errors;++stats_.consecutiveErrors;stats_.lastError=result.error;}
                else stats_.consecutiveErrors=0;
                if(sample.profileProbe){++stats_.profileSamples;stats_.observedProfile=result.ok?clipcore::gameProfile(result.lines):clipcore::GameProfile::Unknown;}
                if(feedCount||kind!=clipcore::HighlightKind::None){if(marks_.size()>=2048)marks_.erase(marks_.begin());marks_.push_back(sample.time);}
                if(feedCount){stats_.feedMarkers+=feedCount;stats_.lastFeedTimestamp=sample.time;}
                if(kind!=clipcore::HighlightKind::None){
                    ++stats_.markers;stats_.lastKind=kind;stats_.lastTimestamp=sample.time;
                }
            }
        }
    }
public:
    ~HighlightWorker(){stop();}
    bool start(std::vector<std::string> names={},bool hud=true,bool feed=true){
        if(thread_.joinable())return true;
        stopping_=false;stats_={};marks_.clear();names_=std::move(names);markHud_=hud;markFeed_=feed;
        try{thread_=std::thread([this]{run();});return true;}catch(...){return false;}
    }
    bool readyForSample(){
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        return lock&&!stopping_&&thread_.joinable()&&!busy_&&!pending_;
    }
    bool submit(QImage image,uint64_t time,bool profileProbe=false){
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock||stopping_||!thread_.joinable())return false;
        if(busy_||pending_){++stats_.skipped;return false;}
        sample_={std::move(image),time,profileProbe};pending_=true;
        lock.unlock();cv_.notify_one();return true;
    }
    std::vector<uint64_t> takeMarkers(){std::lock_guard<std::mutex> lock(mutex_);std::vector<uint64_t> result;result.swap(marks_);return result;}
    Stats stats(){
        std::lock_guard<std::mutex> lock(mutex_);return stats_;
    }
    void stop(){
        if(!thread_.joinable())return;
        {std::lock_guard<std::mutex> lock(mutex_);stopping_=true;pending_=false;sample_={};}
        cv_.notify_one();thread_.join();
        busy_=false;
    }
};
}
