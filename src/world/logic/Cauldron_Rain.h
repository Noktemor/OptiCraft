#pragma once
#include <array>
#include <cstdint>
#include <set>
#include <glm/vec3.hpp>

namespace Cauldron_Rain {
class Index {
    using Cell=std::array<int,3>;
    std::array<std::set<Cell>,20> buckets;
    static unsigned phase(glm::ivec3 p) noexcept{
        return (uint32_t(p.x)*73856093u^uint32_t(p.y)*19349663u^uint32_t(p.z)*83492791u)%20u;
    }
public:
    void clear(){for(auto& b:buckets)b.clear();}
    void track(glm::ivec3 p,bool present){
        auto& b=buckets[phase(p)];
        const Cell key{p.x,p.y,p.z};
        if(present)b.insert(key);else b.erase(key);
    }
    // Recheck only the scheduled slice. A successful change can synchronously
    // notify the index again, so do not hold an iterator to the current key.
    template<class Read,class Pick,class Exposed,class Write>
    void tick(uint64_t tick,bool rain,Read read,Pick pick,Exposed exposed,Write write){
        auto& b=buckets[tick%20];
        unsigned probes=0;
        for(auto it=b.begin();it!=b.end();){
            const auto key=*it++;
            const glm::ivec3 pos{key[0],key[1],key[2]};
            const auto level=read(pos);
            if(!level){b.erase(key);continue;}
            if(!rain||*level>=3||probes>=1||!pick())continue;
            ++probes;
            if(exposed(pos))write(pos,uint8_t(*level+1));
        }
    }
};
}
