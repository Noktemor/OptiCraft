#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>

namespace Echo_Sensor {
inline constexpr float radius=8.f,tuned_radius=16.f,step_stride=1.65f;
inline constexpr uint8_t phase_mask=0x30,footstep_bit=0x40;
inline constexpr uint8_t pending=0x10,active=0x20,rest=0x30;
inline constexpr uint8_t active_ticks=30,rest_ticks=10;
inline constexpr uint8_t step_frequency=1,land_frequency=2,impact_frequency=3,close_frequency=9,open_frequency=10,break_frequency=12,place_frequency=13,blast_frequency=15;
inline constexpr uint8_t note_frequency=open_frequency;

constexpr bool wool(Block_Types t){
    const auto id=static_cast<unsigned>(t);
    return id==261||id==262||(id>=463&&id<=476);
}
constexpr bool active_state(uint8_t m){return (m&phase_mask)==active;}
constexpr uint8_t output(uint8_t m){return active_state(m)?m&15u:0u;}
constexpr uint8_t frequency(uint8_t m){return active_state(m)?(m&footstep_bit?1u:impact_frequency):0u;}
inline uint8_t level(float d,float reach=radius){return static_cast<uint8_t>(std::clamp(int(15.f*(1.f-d/reach)),1,15));}
inline uint8_t relay_level(float d,float reach){return static_cast<uint8_t>(std::clamp(15-int(15.f*d/reach),1,15));}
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

// Only sample parts of the short segment in potentially shielding cells.
// The emitter and the sensor endpoints are still checked for chunk residency.
template<class Read>
bool unblocked(glm::vec3 from,glm::vec3 to,Read&& read){
    const glm::vec3 diff{to.x-from.x,to.y-from.y,to.z-from.z};
    const float len=std::sqrt(diff.x*diff.x+diff.y*diff.y+diff.z*diff.z);
    const int count=std::max(1,int(std::ceil(len*8.f)));
    auto previous=glm::ivec3(int(std::floor(from.x)),int(std::floor(from.y)),int(std::floor(from.z)));
    for(int i=1;i<count;++i){
        const float a=float(i)/float(count);
        const glm::ivec3 cell{int(std::floor(from.x+diff.x*a)),int(std::floor(from.y+diff.y*a)),int(std::floor(from.z+diff.z*a))};
        if(cell==previous)continue;
        previous=cell;
        const auto t=read(cell);
        if(!t||wool(*t))return false;
    }
    return true;
}
}
