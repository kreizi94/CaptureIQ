#include "../src/layer_order.hpp"
#include <cassert>
#include <iostream>
#include <string>
int main(){
    // UI: Cam (foreground), audio, Game (background)
    const std::vector<bool> video{true,false,true};
    auto isVideo=[&](int i){return video[i];};
    assert(clipcore::video_index(3,0,isVideo)==1);
    assert(clipcore::video_index(3,1,isVideo)==-1);
    assert(clipcore::video_index(3,2,isVideo)==0);
    assert(clipcore::video_row(3,0,isVideo)==2);
    assert(clipcore::video_row(3,1,isVideo)==0);
    assert(clipcore::video_row(3,2,isVideo)==-1);
    struct Layer{std::string uuid;int x;bool locked;};
    std::vector<Layer> shorts{{"game",12,false},{"cam",42,true}};
    auto live=shorts;live[1].x=100;
    auto id=[](const Layer& l){return l.uuid;};
    assert(clipcore::reorder_layers(shorts,std::vector<std::string>{"cam","game"},id));
    assert(shorts[0].uuid=="cam"&&shorts[0].x==42&&shorts[0].locked);
    assert(live[0].uuid=="game"&&live[1].x==100);
    assert(!clipcore::reorder_layers(shorts,std::vector<std::string>{"cam","cam"},id));
    assert(!clipcore::reorder_layers(shorts,std::vector<std::string>{"cam","missing"},id));
    assert(shorts[0].uuid=="cam"&&shorts[1].uuid=="game");
    std::cout<<"Layer order and independent layout tests passed\n";
}
