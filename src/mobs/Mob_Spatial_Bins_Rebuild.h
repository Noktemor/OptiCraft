#pragma once
#include "mobs/Mob_Spatial_Bins.h"

// A bin entry is an index into the current owning vector, not a persistent
// entity identity. Rebuild at the start of each consumer phase after any
// compaction/spawn, including same-size remove+append and dimension reset.
template<class Owners,class Include>
void rebuild_mob_bins(Mob_Spatial_Bins& bins,const Owners& owners,Include&& include) {
    bins.clear();
    bins.reserve(owners.size());
    for(std::size_t i=0;i<owners.size();++i){
        const auto& owner=owners[i];
        if(!owner||owner->is_dying()||!include(*owner))continue;
        const auto p=owner->get_position();
        bins.add(p.x,p.z,i);
    }
    bins.finish();
}
