#pragma once
#include <vector>

namespace Hopper_Unload {
// Prepare cooldown changes before removing any resident membership. All keys
// inserted by this attempt are rolled back if allocation fails.
template<class Iterator,class Paused,class Ready,class Resident,class Filter>
void apply(Iterator first,Iterator last,Paused& paused,const Ready& ready,
           Resident& resident,typename Paused::mapped_type step,Filter matches) {
    using Key=typename Paused::key_type;
    std::vector<Key> inserted;
    try {
        for(auto it=first;it!=last;++it) {
            const auto& key=*it;
            if(!matches(key)||!ready.contains(key)||paused.contains(key)) continue;
            inserted.push_back(key); // journal before mutation
            paused.try_emplace(key,step);
        }
    } catch(...) {
        for(const auto& key:inserted) paused.erase(key);
        throw;
    }
    for(auto it=first;it!=last;++it) if(matches(*it)) resident.erase(*it);
}
}
