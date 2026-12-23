#pragma once
#include "rendering/Cave_Dust.h"
#include "world/blocks/Block_Types.h"
#include <optional>

namespace Cave_Drips {
inline constexpr float material=268.f;
inline constexpr unsigned cap=4;
inline constexpr int side=7,tile_size=3,surveys=2,max_fall=8;
inline constexpr glm::ivec3 up{0,1,0};
struct Drop {glm::vec3 center{};float half_width=0.f,half_height=0.f,alpha=0.f,light=0.f;};
struct Frame {std::array<Drop,cap> drops{};unsigned count=0;};

inline bool stone(Block_Types b){
    return b==Block_Types::Stone||b==Block_Types::Deep_Stone||
           b==Block_Types::Wet_Stone||b==Block_Types::Mossy_Stone;
}
inline uint32_t seed(glm::ivec3 p){
    return Cave_Dust::hash(uint32_t(p.x)*0x9e3779b9u^
                           uint32_t(p.y)*0x85ebca6bu^uint32_t(p.z)*0xc2b2ae35u);
}

template<class Block,class Light>
bool damp(glm::ivec3 p,const Block& block,const Light& light){
    const auto roof=block(p);
    if(!roof||!stone(*roof))return false;
    if(block(p-up)!=Block_Types::Air||block(p+up)!=Block_Types::Water)return false;
    const unsigned packed=light(p-up);
    return (packed>>4)<=4u&&(packed&15u)>=6u;
}

template<class Block,class Light>
std::optional<glm::ivec3> survey(glm::ivec2 tile,int eye_y,const Block& block,const Light& light){
    const uint32_t h=seed({tile.x,0,tile.y});
    for(unsigned i=0;i<tile_size*tile_size;++i){
        const int k=int((i+h)%(tile_size*tile_size));
        const int x=tile.x*tile_size+k%tile_size,z=tile.y*tile_size+k/tile_size;
        for(int y=eye_y+1;y<=eye_y+8;++y){
            glm::ivec3 p(x,y,z);
            const auto b=block(p);
            if(!b)break;
            if(*b==Block_Types::Air)continue;
            // Never look through a first non-air voxel to sample the next room.
            if(damp(p,block,light))return p;
            break;
        }
    }
    return {};
}

struct Timing {double period,delay;float x,z;};
inline Timing timing(glm::ivec3 roof){
    const auto h=seed(roof);
    return {7.0+7.0*Cave_Dust::unit(h+1),14.0*Cave_Dust::unit(h+2),
            .26f+.48f*Cave_Dust::unit(h+3),.26f+.48f*Cave_Dust::unit(h+4)};
}

template<class Block,class Light>
std::optional<Drop> fall(glm::ivec3 roof,double seconds,const Block& block,const Light& light){
    const Timing t=timing(roof);
    const float age=float(std::fmod(seconds+t.delay,t.period));
    if(age>1.10f||!damp(roof,block,light))return {};
    // Accelerate from the underside along a fixed world-space line.
    const float descent=std::max(0.f,6.9f*age*age);
    const float head=float(roof.y)-.025f-descent;
    const int cell_y=int(std::floor(head));
    const int depth=roof.y-cell_y;
    if(depth<1||depth>max_fall)return {};
    for(int i=1;i<=depth;++i)
        if(block(roof-i*up)!=Block_Types::Air)return {}; // even glass/liquid stops the drop; unloaded is not air
    const unsigned packed=light({roof.x,cell_y,roof.z});
    if((packed>>4)>4u||(packed&15u)<6u)return {};
    const float exposure=Cave_Dust::smooth(5.f,13.f,float(packed&15u));
    const float length=std::min(.07f+.30f*age,descent+.018f);
    const float fade=Cave_Dust::smooth(.015f,.085f,age)*(1-Cave_Dust::smooth(1.0f,1.10f,age));
    if(fade<=0.f)return {};
    return Drop{{float(roof.x)+t.x,head+length*.5f,float(roof.z)+t.z},
        .024f+.012f*exposure,length*.5f,fade*(.23f+.72f*exposure),exposure};
}

class Sampler {
    struct Slot {glm::ivec2 tile{};std::optional<glm::ivec3> roof{};};
    std::array<Slot,side*side> m_slots{};
    unsigned m_next=0;
    bool m_active=false;
    uint64_t m_generation=0,m_tick=0;
    static int wrap(int i){return (i%side+side)%side;}
public:
    template<class Block,class Light>
    void update(bool active,glm::vec3 eye,uint64_t generation,uint64_t tick,
                const Block& block,const Light& light,Frame& frame){
        frame.count=0;
        if(!active){m_active=false;return;}
        const glm::ivec3 p(glm::floor(eye));
        const unsigned observer=light(p);
        if((observer>>4)>4u||(observer&15u)<4u){m_active=false;return;}
        const bool reset=!m_active||generation!=m_generation||tick<m_tick;
        if(reset){m_active=true;m_generation=generation;m_slots={};m_next=0;}
        const glm::ivec2 center(int(std::floor(eye.x/tile_size)),int(std::floor(eye.z/tile_size)));
        if(reset||tick!=m_tick){
            m_tick=tick;
            for(int i=0;i<surveys;++i){
                const int k=int(m_next++%(side*side));
                const auto tile=center+glm::ivec2(k%side-side/2,k/side-side/2);
                m_slots[wrap(tile.y)*side+wrap(tile.x)]={tile,survey(tile,p.y,block,light)};
            }
        }
        // Limit one emitter per stable ceiling patch; never pick a source
        // across an intervening wall by projecting an effect from the eye.
        std::array<float,cap> best{};
        std::array<glm::ivec3,cap> nearby{};
        best.fill(100.f);
        for(const auto& slot:m_slots){
            if(!slot.roof||std::abs(slot.tile.x-center.x)>side/2||std::abs(slot.tile.y-center.y)>side/2)continue;
            const auto delta=glm::vec3(*slot.roof)+glm::vec3(.5f,0,.5f)-eye;
            float d=glm::dot(delta,delta);
            if(delta.y<0.f||d>=100.f)continue;
            auto q=*slot.roof;
            for(unsigned i=0;i<cap;++i)if(d<best[i]){
                for(;i<cap;++i){std::swap(nearby[i],q);std::swap(best[i],d);}
                break;
            }
        }
        for(unsigned i=0;i<cap&&best[i]<100.f;++i)
            if(auto drop=fall(nearby[i],double(tick)*.05,block,light))frame.drops[frame.count++]=*drop;
    }
};

template<class Vertex>
void append(std::vector<Vertex>& vertices,const Frame& frame,glm::vec3 eye,glm::vec3 right){
    for(unsigned i=0;i<frame.count;++i){
        const auto& f=frame.drops[i];
        const auto delta=f.center-eye;
        const float d=glm::dot(delta,delta);
        const float a=f.alpha*Cave_Dust::smooth(.8f,2.6f,d)*(1-Cave_Dust::smooth(64.f,100.f,d));
        if(a<=.012f)continue;
        const auto r=right*f.half_width;
        const glm::vec3 u(0,f.half_height,0);
        const auto v=[&](glm::vec3 p,float x,float y){
            return Vertex{p.x,p.y,p.z,x,y,f.light,a,0.f,material};
        };
        const auto a0=v(f.center-r-u,0,0),b=v(f.center+r-u,1,0);
        const auto c=v(f.center+r+u,1,1),d0=v(f.center-r+u,0,1);
        vertices.insert(vertices.end(),{a0,b,c,a0,c,d0});
    }
}
}
