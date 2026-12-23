#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include "world/blocks/Block_Types.h"
#include "world/blocks/Chest_Visual.h"

namespace Chest_Lid_State {
struct Key {
    glm::ivec3 cell{};
    uint64_t chunk=0;
    const void* entity=nullptr; // identity comparison only; never dereferenced
    Block_Types type=Block_Types::Air;
    uint8_t meta=0;
    bool operator==(const Key&) const = default;
};
struct Entry {
    Key key{};
    uint8_t before=0, now=0;
};
inline constexpr int travel_ticks=5;
inline float eased(uint8_t step) noexcept {
    const float phase=float(step)/travel_ticks;
    return phase*phase*(3.f-2.f*phase);
}
inline bool paired(const Key& a,const Key& b) noexcept {
    if(!Chest_Visual::joined(a.meta)||!Chest_Visual::joined(b.meta)||
       a.type!=b.type||Chest_Visual::facing(a.meta)!=Chest_Visual::facing(b.meta)||
       Chest_Visual::half(a.meta)==Chest_Visual::half(b.meta))return false;
    auto peer=a.cell;
    peer[Chest_Visual::along_x(Chest_Visual::facing(a.meta))?0:2]+=Chest_Visual::half(a.meta)?-1:1;
    return peer==b.cell;
}
struct Track {
    std::array<Entry,4> entries{};
    size_t count=0;
    uint64_t generation=0,tick=0;
    int32_t dimension=0;
    template<class Resident>
    void advance(uint64_t world,int32_t dim,uint64_t next_tick,
                 const std::array<Key,2>& opened,size_t open_count,Resident&& resident){
        if(generation!=world||dimension!=dim||next_tick<tick){count=0;tick=next_tick;}
        generation=world;dimension=dim;
        const auto steps=std::min<uint64_t>(next_tick-tick,travel_ticks);
        tick=next_tick;
        const auto is_open=[&](const Key& k){
            for(size_t i=0;i<open_count;++i)if(opened[i]==k)return true;
            return false;
        };
        for(size_t i=0;i<count;){
            auto& e=entries[i];
            if(!resident(e.key)){e=entries[--count];continue;}
            if(steps){
                const int direction=is_open(e.key)?1:-1;
                auto after=[&](uint64_t n){
                    return static_cast<uint8_t>(std::clamp(int(e.now)+direction*int(n),0,travel_ticks));
                };
                e.before=after(steps-1);e.now=after(steps);
            }
            if(e.now==0&&e.before==0&&!is_open(e.key)){e=entries[--count];continue;}
            ++i;
        }
        for(size_t i=0;i<open_count;++i){
            const auto& k=opened[i];
            if(std::any_of(entries.begin(),entries.begin()+count,[&](const Entry& e){return e.key==k;}))continue;
            if(count==entries.size()){
                // Bound the immediate replacement cost. If another container
                // opens too quickly, retire the least visible OLD assembly
                // together, never leave just one animated half behind.
                size_t victim=count;int least=travel_ticks+1;
                for(size_t j=0;j<count;++j)
                    if(!is_open(entries[j].key)&&entries[j].now<least){victim=j;least=entries[j].now;}
                if(victim==count)continue;
                const auto old=entries[victim].key;
                entries[victim]=entries[--count];
                for(size_t j=0;j<count;++j)
                    if(!is_open(entries[j].key)&&paired(old,entries[j].key)){
                        entries[j]=entries[--count];break;
                    }
            }
            entries[count++]={k,0,0};
        }
    }
};
}
