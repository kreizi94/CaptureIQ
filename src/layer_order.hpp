#pragma once
#include <algorithm>
#include <vector>
#include <utility>

namespace clipcore {
// UI rows front-to-back, compositor slots back-to-front. Audio-only rows
// are intentionally excluded from the compositor's index space.
template<class IsVideo>
int video_index(int count,int row,IsVideo isVideo){
    if(row<0||row>=count||!isVideo(row))return -1;
    int index=0;
    for(int i=count-1;i>row;--i)if(isVideo(i))++index;
    return index;
}
template<class IsVideo>
int video_row(int count,int index,IsVideo isVideo){
    if(index<0)return -1;
    for(int i=count-1;i>=0;--i)if(isVideo(i)&&index--==0)return i;
    return -1;
}
// Reorder atomically; reject duplicate, missing, or foreign UUIDs without
// touching the existing transforms, source references or visibility.
template<class Layer,class Id,class Identity>
bool reorder_layers(std::vector<Layer>& layers,const std::vector<Id>& order,Identity id){
    if(order.size()!=layers.size())return false;
    std::vector<Layer> next;next.reserve(layers.size());
    for(const auto& key:order){
        const auto it=std::find_if(layers.begin(),layers.end(),[&](const auto& layer){return id(layer)==key;});
        if(it==layers.end()||std::any_of(next.begin(),next.end(),[&](const auto& layer){return id(layer)==key;}))return false;
        next.push_back(*it);
    }
    layers=std::move(next);return true;
}
}
