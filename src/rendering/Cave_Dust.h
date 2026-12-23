#pragma once
#include "world/blocks/Torch_Flame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace Cave_Dust {
inline constexpr unsigned source_cap=6;
inline constexpr unsigned motes_per_source=4;
inline constexpr unsigned mote_cap=source_cap*motes_per_source;
inline constexpr float tau=6.28318531f;
inline constexpr float material=264.f; // separate from rain (258/261) and emissive sprites
struct Mote {glm::vec3 center{};float half=0.f,opacity=0.f,energy=0.f;};
struct Frame {std::array<Mote,mote_cap> motes{};unsigned count=0;};

inline uint32_t hash(uint32_t v){
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
inline float unit(uint32_t v){return float(hash(v)&65535u)/65536.f;}
inline float smooth(float lo,float hi,float v){
    const float t=std::clamp((v-lo)/(hi-lo),0.f,1.f);
    return t*t*(3.f-2.f*t);
}

// A small DDA guards against air on the other side of even a glass wall.
// Skip the source voxel itself (it contains a torch); every crossed cell
// after it must be loaded air. Fixed bound covers the short halo reach.
template<class Air>
bool open_path(glm::vec3 from,glm::vec3 to,Air&& is_air){
    glm::ivec3 cell(glm::floor(from));const glm::ivec3 target(glm::floor(to));
    if(cell==target)return true;
    const glm::vec3 delta=to-from;
    glm::ivec3 step{};
    glm::vec3 next{},stride{};
    for(int axis=0;axis<3;++axis){
        if(std::abs(delta[axis])<1e-6f){
            next[axis]=stride[axis]=std::numeric_limits<float>::infinity();continue;
        }
        step[axis]=delta[axis]>0.f?1:-1;
        const float boundary=float(cell[axis]+(step[axis]>0?1:0));
        next[axis]=(boundary-from[axis])/delta[axis];
        stride[axis]=1.f/std::abs(delta[axis]);
    }
    for(int i=0;i<8;++i){
        const float reach=std::min({next.x,next.y,next.z});
        if(reach>1.f)return false;
        for(int axis=0;axis<3;++axis)if(next[axis]<=reach+1e-6f){
            cell[axis]+=step[axis];next[axis]+=stride[axis];
        }
        if(!is_air(cell))return false;
        if(cell==target)return true;
    }
    return false;
}

// Only the simulation owner may inspect air and voxel light. The renderer
// gets positions already confirmed lit/clear, not a mutable particle list.
template<class Light,class Air>
void capture(std::span<const Torch_Flame::Emitter> torches,double seconds,
             Light&& packed_light,Air&& is_air,Frame& frame){
    frame.count=0;
    unsigned samples=0;
    for(const auto& source:torches){
        if(source.copper)continue;
        if(samples++==source_cap)break;
        const auto seedCell=source.cell;
        const unsigned sourceLight=packed_light(seedCell);
        if((sourceLight>>4)>4u || (sourceLight&15u)<10u)continue;
        const uint32_t sourceSeed=uint32_t(seedCell.x)*0x9e3779b9u^
                                  uint32_t(seedCell.y)*0x85ebca6bu^uint32_t(seedCell.z)*0xc2b2ae35u;
        const glm::vec3 tip=source.tip();
        for(unsigned i=0;i<motes_per_source;++i){
            const uint32_t seed=hash(sourceSeed+7919u*i);
            const float orbit=unit(seed+97u)*tau;
            const float radius=.38f+1.12f*unit(seed+41u);
            // Two slow offsets give drift through the pocket, rather than the
            // upward spray of embers or emission aimed at the camera.
            const double period=6.6+4.2*unit(seed+827u);
            const float phase=float(std::fmod(seconds,period)/period)*tau+tau*unit(seed+13u);
            const float bob=.12f+.19f*unit(seed+127u);
            const glm::vec3 center=tip+glm::vec3(
                radius*std::cos(orbit)+.36f*std::sin(phase),
                -.34f+1.39f*unit(seed+613u)+bob*std::sin(phase+orbit),
                radius*std::sin(orbit)+.31f*std::cos(phase));
            const glm::ivec3 cell(glm::floor(center));
            if(!is_air(cell))continue;
            const unsigned packed=packed_light(cell);
            const unsigned sky=packed>>4,block=packed&15u;
            if(sky>4u||block<9u||!open_path(tip,center,is_air))continue;
            const float energy=float(block)/15.f;
            const float a=(.53f+.24f*unit(seed+811u))*smooth(8.f,13.f,float(block));
            frame.motes[frame.count++]={center,.012f+.022f*unit(seed+196u),a,energy};
        }
    }
}

template<class Vertex>
void append(std::vector<Vertex>& vertices,const Frame& particles,glm::vec3 eye,glm::vec3 right,glm::vec3 up){
    for(unsigned i=0;i<particles.count;++i){
        const auto& m=particles.motes[i];
        const glm::vec3 dv=m.center-eye;
        const float distance2=glm::dot(dv,dv);
        const float visible=smooth(.6f,2.0f,distance2)*(1.f-smooth(98.f,225.f,distance2));
        if(visible<=0.f)continue;
        const auto r=right*m.half,u=up*m.half;
        const auto v=[&](glm::vec3 p,float x,float y){
            return Vertex{p.x,p.y,p.z,x,y,m.energy,m.opacity*visible,0.f,material};
        };
        const auto a=v(m.center-r-u,0.f,0.f),b=v(m.center+r-u,1.f,0.f);
        const auto c=v(m.center+r+u,1.f,1.f),d=v(m.center-r+u,0.f,1.f);
        vertices.insert(vertices.end(),{a,b,c,a,c,d});
    }
}
}
