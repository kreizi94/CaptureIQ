#include "../native/update_http.hpp"
#include <cassert>
#include <iostream>
int main(int argc,char** argv){
    std::string buf; char payload[]="test";
    assert(captureiq::updateWrite(payload,1,4,&buf)==4&&buf=="test");
    buf.resize(2*1024*1024);
    assert(captureiq::updateWrite(payload,1,4,&buf)==0);
    std::atomic_bool canceled{true};
    assert(captureiq::updateProgress(&canceled,0,0,0,0)==1);
    if(argc>1&&std::string(argv[1])=="--live"){
        if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)return 1;
        canceled=false;
        auto r=captureiq::fetchReleases(canceled);
        curl_global_cleanup();
        if(!r.ok()||r.body.empty()||r.body.front()!='['){
            std::cerr<<"GitHub TLS probe failed: "<<r.status<<" "<<r.error<<"\n";return 1;
        }
        std::cout<<"GitHub TLS probe OK (HTTP "<<r.status<<")\n";
    }
    std::cout<<"Update transport tests passed\n";
}
