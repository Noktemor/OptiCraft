#pragma once
#include "world/blocks/Wool_Carpet.h"
#include <algorithm>
#include <array>
#include <limits>
#include <cmath>

namespace Echo_Sensor {
inline constexpr float radius=8.f,tuned_radius=16.f,step_stride=1.65f;
inline constexpr uint8_t phase_mask=0x30,footstep_bit=0x40;
inline constexpr uint8_t pending=0x10,active=0x20,rest=0x30;
inline constexpr uint8_t active_ticks=30,rest_ticks=10;
inline constexpr uint8_t step_frequency=1,land_frequency=2,impact_frequency=3,close_frequency=9,open_frequency=10,block_change_frequency=11,break_frequency=12,place_frequency=13,blast_frequency=15;
inline constexpr uint8_t note_frequency=open_frequency;

constexpr bool wool(Block_Types t){
    const auto id=static_cast<unsigned>(t);
    return id==261||id==262||(id>=463&&id<=476);
}
constexpr bool carpet(Block_Types t){return Wool_Carpet::is(t);}
constexpr bool dampens_contact(Block_Types t){return wool(t)||carpet(t);}
constexpr bool preferred(float distance,uint8_t event,float previous_distance,uint8_t previous_event){
    return distance<previous_distance||(distance==previous_distance&&event>previous_event);
}

constexpr bool active_state(uint8_t m){return (m&phase_mask)==active;}
constexpr uint8_t output(uint8_t m){return active_state(m)?m&15u:0u;}
constexpr uint8_t frequency(uint8_t m){return active_state(m)?(m&footstep_bit?1u:impact_frequency):0u;}
// Java 26.4.1 delivers power using occupied block coordinates. Range
// checking and flight time still use the continuous event position.
inline uint8_t level(glm::vec3 origin,glm::ivec3 receiver,float reach=radius){
    const double x=std::floor(origin.x)-receiver.x;
    const double y=std::floor(origin.y)-receiver.y;
    const double z=std::floor(origin.z)-receiver.z;
    const float d=static_cast<float>(std::sqrt(x*x+y*y+z*z));
    return static_cast<uint8_t>(std::max(1,15-static_cast<int>(std::floor((15.0/reach)*d))));
}
template<class Resident>
bool adjacent_ready(glm::ivec3 chunk,Resident&& loaded){
    for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz)
        if(!loaded(chunk.x+dx,chunk.y,chunk.z+dz))return false;
    return true;
}
inline uint8_t delay(float d){return static_cast<uint8_t>(std::clamp(int(d),1,16));}

inline constexpr uint8_t tuned_direction=3u,tuned_active=128u,tuned_power=60u;
inline constexpr uint8_t tuned_active_base=32,tuned_rest_base=64,tuned_active_ticks=10;
constexpr bool sensor(Block_Types t){return t==Block_Types::Echo_Sensor||t==Block_Types::Tuned_Echo;}
constexpr uint8_t tuned_output(uint8_t m){return m&tuned_active?(m&tuned_power)>>2u:0u;}
constexpr uint8_t tuned_frequency(uint8_t m){return m&tuned_active?(m&footstep_bit?1u:impact_frequency):0u;}
constexpr bool tuned_timer_valid(unsigned v){
    return (v>tuned_active_base&&v<=tuned_active_base+tuned_active_ticks)||
           (v>tuned_rest_base&&v<=tuned_rest_base+rest_ticks);
}

// Occlusion uses occupied-cell centers, not the continuous position used
// for range/delay. A corner only shields when all six slightly shifted
// source rays hit wool. A ray through an unloaded cell cannot prove a path.
template<class Read>
bool unblocked(glm::vec3 from,glm::vec3 to,Read&& read){
    const std::array<double,3> origin={std::floor(double(from.x))+.5,
        std::floor(double(from.y))+.5,std::floor(double(from.z))+.5};
    const std::array<double,3> target={std::floor(double(to.x))+.5,
        std::floor(double(to.y))+.5,std::floor(double(to.z))+.5};
    constexpr double offset=static_cast<double>(1e-5f), extend=1e-7;
    constexpr double inf=std::numeric_limits<double>::infinity();
    for(int axis=0;axis<3;++axis)for(int sign:{-1,1}){
        auto start=origin;
        start[axis]+=sign*offset;
        std::array<int,3> cell{},direction{};
        std::array<double,3> next{},stride{};
        for(int i=0;i<3;++i){
            const double begin=start[i]+extend*(start[i]-target[i]);
            const double end=target[i]+extend*(target[i]-start[i]);
            const double delta=end-begin;
            cell[i]=static_cast<int>(std::floor(begin));
            direction[i]=(delta>0.)-(delta<0.);
            stride[i]=direction[i]?1./std::abs(delta):inf;
            const double frac=begin-cell[i];
            next[i]=direction[i]?stride[i]*(direction[i]>0?1.-frac:frac):inf;
        }
        for(;;){
            const auto material=read(glm::ivec3{cell[0],cell[1],cell[2]});
            if(!material||wool(*material))break;
            // At a simultaneous crossing Java checks Z before Y before X.
            const int i=next[0]<next[1]&&next[0]<next[2]?0:(next[1]<next[2]?1:2);
            if(next[i]>1.)return true;
            cell[i]+=direction[i];
            next[i]+=stride[i];
        }
    }
    return false;
}
}
