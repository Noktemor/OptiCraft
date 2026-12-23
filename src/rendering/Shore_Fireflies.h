#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace Shore_Fireflies {
inline constexpr float material=266.f;
inline constexpr unsigned colonies=4, per_colony=3, cap=colonies*per_colony;
inline constexpr int side=7, stride=4, surveys_per_tick=2;
struct Fly {glm::vec3 center{};float half=0.f,pulse=0.f,alpha=0.f;};
struct Frame {std::array<Fly,cap> flies{};unsigned count=0;};
struct Anchor {glm::ivec3 plant{},water{},inland{};};

inline uint32_t hash(uint32_t v){
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
inline uint32_t seed(glm::ivec3 p){
    return hash(uint32_t(p.x)*0x9e3779b9u^uint32_t(p.y)*0x85ebca6bu^uint32_t(p.z)*0xc2b2ae35u);
}
inline float unit(uint32_t v){return float(hash(v)&65535u)/65536.f;}
inline float smooth(float lo,float hi,float value){
    const float t=std::clamp((value-lo)/(hi-lo),0.f,1.f);
    return t*t*(3-2*t);
}
inline float dusk(float t){
    // Solar time is 0 at sunrise, .25 at noon, .5 at sunset.
    return smooth(.479f,.515f,t)*(1-smooth(.579f,.634f,t));
}
inline bool plant(Block_Types b){
    return b==Block_Types::Reed||b==Block_Types::Cattail||b==Block_Types::Bog_Grass;
}

template<class Block>
bool pool(glm::ivec3 w,glm::ivec3 inland,const Block& block){
    const glm::ivec3 along(inland.z,0,-inland.x);
    const auto water=[&](glm::ivec3 p){return block(p)==Block_Types::Water;};
    if(!water(w)||!water(w-inland)||block(w+glm::ivec3(0,1,0))!=Block_Types::Air)return false;
    return (water(w+along)&&water(w+along-inland))||(water(w-along)&&water(w-along-inland));
}

template<class Block,class Open,class Fresh>
std::optional<Anchor> survey(glm::ivec2 tile,int y,const Block& block,const Open& outdoor,const Fresh& freshwater){
    const auto id=seed({tile.x,0,tile.y});
    constexpr glm::ivec3 cardinal[]={{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
    for(unsigned i=0;i<stride*stride;++i){
        const int index=int((i+id)%(stride*stride));
        const int x=tile.x*stride+index%stride,z=tile.y*stride+index/stride;
        // A narrow band around an observer reasonably close to the bank.
        for(int py=y-6;py<=y+2;++py){
            const glm::ivec3 p(x,py,z);
            const auto b=block(p);
            if(!b||!plant(*b)||block(p-glm::ivec3(0,1,0))==b)continue;
            for(unsigned j=0;j<4;++j){
                const auto d=cardinal[(j+id)%4];
                const glm::ivec3 w=p-d-glm::ivec3(0,1,0);
                if(!pool(w,d,block))continue;
                // At most one exact roof and biome query per tile survey.
                if(!freshwater(w)||!outdoor(w+glm::ivec3(0,1,0)))return {};
                return Anchor{p,w,d};
            }
        }
    }
    return {};
}

inline Fly flight(const Anchor& shore,unsigned index,double time,float evening){
    constexpr float tau=6.28318531f;
    const uint32_t h=hash(seed(shore.plant)+index*173u);
    const auto phase=[&](double period,uint32_t k){
        return float(std::fmod(time,period)/period)*tau+tau*unit(h+k);
    };
    const float a=phase(6.0+5.6*unit(h+6),1),b=phase(2.8+4.4*unit(h+8),2);
    const glm::vec3 inward(shore.inland),along(inward.z,0,-inward.x);
    const auto center=glm::vec3(shore.plant)+glm::vec3(.5f,.48f,.5f)
        +inward*(-.60f-.47f*std::sin(a)-.16f*std::sin(b))
        +along*(.85f*std::cos(a)+.33f*std::sin(b)+.56f*(unit(h+3)-.5f))
        +glm::vec3(0,.58f*unit(h+7)+.24f*std::sin(a+b)+.14f*std::cos(b),0);
    const float glow=smooth(.40f,.99f,std::cos(phase(2.7+3.7*unit(h+9),13)));
    return {center,.047f+.019f*unit(h+4),glow,evening*(.005f+.88f*glow)};
}

class Sampler {
    struct Site {glm::ivec2 tile{};bool valid=false;std::optional<Anchor> anchor;};
    std::array<Site,side*side> m_sites{};
    unsigned m_next=0;
    bool m_active=false,m_open=false;
    uint64_t m_generation=0,m_tick=0,m_observer_tick=0;
    glm::ivec3 m_observer{};
    static int wrap(int i){return (i%side+side)%side;}
public:
    template<class Block,class Sky,class Open,class Fresh>
    void update(bool active,float evening,glm::vec3 eye,uint64_t generation,uint64_t tick,
                const Block& block,const Sky& sky,const Open& outdoor,const Fresh& freshwater,Frame& output){
        output.count=0;
        if(!active||evening<=0){m_active=false;return;}
        const glm::ivec3 p(glm::floor(eye));
        const bool new_session=!m_active||m_generation!=generation||tick<m_tick;
        if(new_session){m_sites={};m_next=0;m_open=false;m_active=true;m_generation=generation;}
        if(sky(p)<13u)return;
        if(new_session||p!=m_observer||tick-m_observer_tick>=10){
            m_observer=p;m_observer_tick=tick;m_open=outdoor(p);
        }
        if(!m_open)return;
        const glm::ivec2 center(int(std::floor(eye.x/stride)),int(std::floor(eye.z/stride)));
        if(new_session||tick!=m_tick){
            m_tick=tick;
            for(int i=0;i<surveys_per_tick;++i){
                const int k=int(m_next++%(side*side));
                const glm::ivec2 tile=center+glm::ivec2(k%side-side/2,k/side-side/2);
                auto& slot=m_sites[wrap(tile.y)*side+wrap(tile.x)];
                slot={tile,true,survey(tile,p.y,block,outdoor,freshwater)};
            }
        }
        // No sticky particle emitter or persistent state in a save. Rank the
        // confirmed nearby sites and sample their flight by simulation time.
        std::array<const Anchor*,colonies> nearest{};
        std::array<float,colonies> distances{};
        distances.fill(196.f);
        for(const auto& slot:m_sites){
            if(!slot.valid||!slot.anchor||std::abs(slot.tile.x-center.x)>side/2||
                                             std::abs(slot.tile.y-center.y)>side/2)continue;
            const auto& site=*slot.anchor;
            const auto delta=glm::vec3(site.plant)+glm::vec3(.5f)-eye;
            const float d=glm::dot(delta,delta);
            for(unsigned i=0;i<colonies;++i)if(d<distances[i]){
                const Anchor* ptr=&site;float dist=d;
                for(;i<colonies;++i){std::swap(nearest[i],ptr);std::swap(distances[i],dist);}
                break;
            }
        }
        for(const auto* habitat:nearest){
            if(!habitat)break;
            const auto b=block(habitat->plant);
            // Edits/unloading remove candidates immediately, even before the next survey.
            if(!b||!plant(*b)||!pool(habitat->water,habitat->inland,block))continue;
            for(unsigned j=0;j<per_colony;++j){
                auto f=flight(*habitat,j,double(tick)*.05,evening);
                const glm::ivec3 cell(glm::floor(f.center));
                if(f.alpha>.018f&&block(cell)==Block_Types::Air&&sky(cell)>=13u)output.flies[output.count++]=f;
            }
        }
    }
};

template<class Vertex>
void append(std::vector<Vertex>& vertices,const Frame& frame,glm::vec3 eye,glm::vec3 right,glm::vec3 up){
    for(unsigned i=0;i<frame.count;++i){
        const auto& f=frame.flies[i];
        const auto delta=f.center-eye;
        const float d=glm::dot(delta,delta);
        const float a=f.alpha*smooth(.9f,3.f,d)*(1-smooth(116.f,196.f,d));
        if(a<=.01f)continue;
        const auto r=right*f.half,u=up*f.half;
        const auto vertex=[&](glm::vec3 p,float x,float y){
            return Vertex{p.x,p.y,p.z,x,y,f.pulse,a,0.f,material};
        };
        const auto a0=vertex(f.center-r-u,0,0),b=vertex(f.center+r-u,1,0);
        const auto c=vertex(f.center+r+u,1,1),d0=vertex(f.center-r+u,0,1);
        vertices.insert(vertices.end(),{a0,b,c,a0,c,d0});
    }
}
}
