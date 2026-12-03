#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <vector>
#include "world/blocks/Block_Types.h"

// Pure discovery, no writes or generation while tracing. Each cell is read once.
namespace Blast_Plan {
struct Sample { Block_Types type; float resistance; bool unbreakable; };
struct Result { std::vector<glm::ivec3> destroy, chain; };
inline const std::vector<glm::vec3>& directions(){
    static const auto dirs=[] {
        std::vector<glm::vec3> v;
        v.reserve(1538);
        for(int x=-8;x<=8;++x)for(int y=-8;y<=8;++y)for(int z=-8;z<=8;++z)
            if(std::max({std::abs(x),std::abs(y),std::abs(z)})==8)
                v.push_back(glm::normalize(glm::vec3(x,y,z)));
        return v;
    }();
    return dirs;
}
template<class Read, class Rng>
Result collect(glm::ivec3 center,float radius,Read&& read,Rng& rng){
    Result out;
    if(!std::isfinite(radius)||radius<=0.f||radius>16.f)return out;
    constexpr float step=.3f, loss=.225f;
    const int extent=int(std::ceil(std::ceil(radius*1.3f/loss)*step))+1;
    const int side=2*extent+1;
    struct Entry { Sample sample{Block_Types::Air,0,false}; bool read=false,valid=false,marked=false; };
    std::vector<Entry> cells(size_t(side)*side*side);
    auto at=[&](glm::ivec3 off)->Entry&{return cells[(size_t(off.y+extent)*side+off.z+extent)*side+off.x+extent];};
    std::uniform_real_distribution<float> jitter(.7f,1.3f);
    for(const auto& dir:directions()){
        float energy=radius*jitter(rng);glm::vec3 pos(.5f);
        while(energy>0.f){
            pos+=dir*step;
            const glm::ivec3 off=glm::ivec3(glm::floor(pos));
            if(glm::any(glm::greaterThan(glm::abs(off),glm::ivec3(extent))))break;
            auto& e=at(off);
            if(!e.read){e.read=true;if(auto sample=read(center+off)){e.sample=*sample;e.valid=true;}}
            if(!e.valid)break;
            // Source disappears; it must not absorb the energy of its own blast.
            if(off!=glm::ivec3(0)&&e.sample.type!=Block_Types::Air){
                if(e.sample.unbreakable)break;
                energy-=(std::max(0.f,e.sample.resistance)+.3f)*step;
                if(energy>0.f&&!e.marked){
                    e.marked=true;
                    (e.sample.type==Block_Types::Dynamite?out.chain:out.destroy).push_back(center+off);
                }
            }
            energy-=loss;
        }
    }
    auto& source=at(glm::ivec3(0));
    if(source.valid&&source.sample.type!=Block_Types::Air&&!source.sample.unbreakable)out.destroy.push_back(center);
    return out;
}
}
