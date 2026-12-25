#pragma once
#include "mobs/Mob_Spatial_Bins.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <functional>
#include <vector>
namespace Entity_Cramming {
inline constexpr int damage=6;
struct Body {const void* key;glm::vec3 feet;float radius,height;};
inline bool overlaps(const Body& a,const Body& b) noexcept{
    return std::abs(a.feet.x-b.feet.x)<a.radius+b.radius&&
           std::abs(a.feet.z-b.feet.z)<a.radius+b.radius&&
           a.feet.y<b.feet.y+b.height&&b.feet.y<a.feet.y+a.height;
}
// Immutable owner-local snapshot. Never keep actor identities past the pulse.
class Snapshot {
    std::vector<Body> bodies;
    Mob_Spatial_Bins bins;
    float largest=0.f;
    unsigned limit;
    glm::vec3 center;
public:
    Snapshot(unsigned max,glm::vec3 around):limit(max),center(around){}
    template<class World> void add(const void* key,glm::vec3 p,float r,float h,const World& world){
        auto d=p-center;
        if(!limit||!key||!std::isfinite(r)||!std::isfinite(h)||r<=0||r>8||h<=0||h>16||
           !std::isfinite(glm::dot(d,d))||glm::dot(d,d)>148.f*148.f)return;
        // Count only bodies whose exact collision volume is resident.
        const auto lo=glm::ivec3(glm::floor(p-glm::vec3(r,0,r)));
        const auto hi=glm::ivec3(glm::floor(p+glm::vec3(r,h,r)-glm::vec3(.001f)));
        const auto first=world.get_chunk_coords_for_world(lo.x,lo.y,lo.z);
        const auto last=world.get_chunk_coords_for_world(hi.x,hi.y,hi.z);
        for(int x=first.x;x<=last.x;++x)for(int y=first.y;y<=last.y;++y)for(int z=first.z;z<=last.z;++z)
            if(!world.is_chunk_loaded(x,y,z))return;
        bodies.push_back({key,p,r,h});
    }
    void finish(){
        if(bodies.size()<=limit)return;
        std::sort(bodies.begin(),bodies.end(),[](auto& a,auto& b){return std::less<const void*>{}(a.key,b.key);});
        bodies.erase(std::unique(bodies.begin(),bodies.end(),[](auto& a,auto& b){return a.key==b.key;}),bodies.end());
        bins.reserve(bodies.size());
        for(size_t i=0;i<bodies.size();++i){const auto& b=bodies[i];largest=std::max(largest,b.radius);bins.add(b.feet.x,b.feet.z,i);}
        bins.finish();
    }
    bool crowded(const void* key)const{
        if(!limit||bodies.size()<=limit||!largest)return false;
        const auto i=std::lower_bound(bodies.begin(),bodies.end(),key,[](const Body& b,const void* k){return std::less<const void*>{}(b.key,k);});
        if(i==bodies.end()||i->key!=key)return false;
        unsigned count=0;
        return bins.visit(i->feet.x,i->feet.z,i->radius+largest,[&](size_t j){
            const auto& b=bodies[j];return b.key!=key&&overlaps(*i,b)&&++count>=limit;
        });
    }
    int pulse(const void* key)const{return crowded(key)?damage:0;}
};
}
