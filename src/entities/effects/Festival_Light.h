#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <glm/vec3.hpp>
#include <optional>
#include "world/blocks/Block_Types.h"

// Transient presentation events, not entities or physics objects.
namespace Festival_Light {
enum class Tone : uint8_t { Amber, Azure, Ruby };
inline constexpr std::optional<Tone> tone_for(Block_Types type) noexcept {
    switch(type){
        case Block_Types::Amber_Festival_Light:return Tone::Amber;
        case Block_Types::Azure_Festival_Light:return Tone::Azure;
        case Block_Types::Ruby_Festival_Light:return Tone::Ruby;
        default:return std::nullopt;
    }
}
struct Flight { glm::vec3 origin{}; uint64_t tick=0; Tone tone=Tone::Amber; };
inline constexpr size_t capacity=6;
inline constexpr uint64_t ascent_ticks=19,lifetime_ticks=50,rearm_ticks=4;
inline constexpr float rise_blocks=10.f,check_height=11.6f,min_upward_aim=.20f;
enum class Result : uint8_t { Launched, Blocked, Busy, Aborted };

inline constexpr const char* tone_name(Tone tone) noexcept {
    switch(tone){
        case Tone::Amber:return "Amber";
        case Tone::Azure:return "Azure";
        case Tone::Ruby:return "Ruby";
    }
    return "Unknown";
}

struct Frame {
    std::array<Flight,capacity> entries{};
    size_t count=0;
    [[nodiscard]] std::span<const Flight> flights() const noexcept {return {entries.data(),count};}
};

// Only a loaded, known-air cell passes. Never request a new chunk here.
template<class Read_Air>
bool clear_column(glm::vec3 origin,int min_y,int max_y,Read_Air&& air){
    for(int i=0;i<3;++i)
        if(!std::isfinite(origin[i])||std::abs(origin[i])>1.e7f)return false;
    const int x=int(std::floor(origin.x)),z=int(std::floor(origin.z));
    const int lo=int(std::floor(origin.y)),hi=int(std::floor(origin.y+check_height));
    if(lo<min_y||hi>max_y)return false;
    for(int y=lo;y<=hi;++y)if(!air(x,y,z))return false;
    return true;
}

class State {
    Frame m_live{};
    uint64_t m_last=0,m_last_step=0;
    bool m_has_last=false,m_has_step=false;
    void prune(uint64_t tick) noexcept {
        size_t next=0;
        for(const auto& e:m_live.flights())
            if(tick>=e.tick&&tick-e.tick<lifetime_ticks)m_live.entries[next++]=e;
        m_live.count=next;
    }
public:
    void reset() noexcept {m_live.count=0;m_has_last=false;m_has_step=false;}
    [[nodiscard]] const Frame& frame() const noexcept {return m_live;}
    template<class Clear,class Consume>
    Result launch(Tone tone,glm::vec3 origin,uint64_t tick,Clear&& clear,Consume&& consume,bool automatic=false){
        prune(tick);
        if(m_live.count==capacity||(!automatic&&m_has_last&&tick>=m_last&&tick-m_last<rearm_ticks))return Result::Busy;
        if(!clear(origin))return Result::Blocked;
        // Fixed capacity was checked first; publication cannot allocate
        // or fail once the inventory confirms use of the selected stack.
        if(!consume())return Result::Aborted;
        m_live.entries[m_live.count++]={origin,tick,tone};
        if(!automatic){m_last=tick;m_has_last=true;}
        return Result::Launched;
    }
    template<class On_Burst>
    void step(uint64_t tick,On_Burst&& burst){
        if(m_has_step&&tick==m_last_step)return;
        m_last_step=tick;m_has_step=true;prune(tick);
        for(const auto& e:m_live.flights())
            if(tick-e.tick==ascent_ticks)burst(e);
    }
};
}
