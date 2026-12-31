#pragma once
#include <curl/curl.h>
#include <atomic>
#include <string>
#include <cstddef>
namespace captureiq {
struct UpdateHttpResult {
    std::string body;
    std::string error;
    long status{};
    bool ok()const{return error.empty()&&status==200;}
};
inline std::size_t updateWrite(char* ptr,std::size_t size,std::size_t count,void* context){
    auto& out=*static_cast<std::string*>(context);
    constexpr std::size_t limit=2*1024*1024;
    if(size&&count>(limit-out.size())/size)return 0;
    const auto n=size*count;
    out.append(ptr,n);return n;
}
inline int updateProgress(void* context,curl_off_t,curl_off_t,curl_off_t,curl_off_t){
    return static_cast<std::atomic_bool*>(context)->load()?1:0;
}
inline UpdateHttpResult fetchReleases(std::atomic_bool& cancelled){
    UpdateHttpResult result;
    CURL* curl=curl_easy_init();
    if(!curl){result.error="curl_easy_init failed";return result;}
    char error[CURL_ERROR_SIZE]{};
    curl_slist* headers=curl_slist_append(nullptr,"Accept: application/vnd.github+json");
    curl_easy_setopt(curl,CURLOPT_URL,"https://api.github.com/repos/kreizi94/CaptureIQ/releases?per_page=30");
    curl_easy_setopt(curl,CURLOPT_USERAGENT,"CaptureIQ-Shorts");
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,5000L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,10000L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,&updateWrite);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&result.body);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,&updateProgress);
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,&cancelled);
    curl_easy_setopt(curl,CURLOPT_ERRORBUFFER,error);
    const auto rc=curl_easy_perform(curl);
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&result.status);
    if(rc!=CURLE_OK)result.error=error[0]?error:curl_easy_strerror(rc);
    else if(result.status!=200)result.error="HTTP "+std::to_string(result.status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return result;
}
}
