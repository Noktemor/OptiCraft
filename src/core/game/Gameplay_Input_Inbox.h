#ifndef OPTICRAFT_GAMEPLAY_INPUT_INBOX_H
#define OPTICRAFT_GAMEPLAY_INPUT_INBOX_H

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include "input/Simulation_Input_Inbox.h"

// Discrete commands use a bounded FIFO. Riding levels replace the previous
// sample and never consume FIFO capacity. One producer, one consumer, no
// frame allocation. World/UI reset invalidates both channels.
class Gameplay_Input_Inbox final {
public:
    enum Key : std::uint32_t {
        Settings=1u<<0, Waypoints=1u<<1, Grid=1u<<2, Circle=1u<<3,
        Labels=1u<<4, Map=1u<<5, ZoomOut=1u<<6, ZoomIn=1u<<7,
        Enlarged=1u<<8, Rotating=1u<<9, Radar=1u<<10, Mode=1u<<11,
        Add=1u<<12, Remove=1u<<13, CycleGame=1u<<14, Debug=1u<<15,
        Extended=1u<<16, AdvanceTime=1u<<17, Previous=1u<<18, Next=1u<<19,
        Cargo=1u<<20, Jump=1u<<21, Dismount=1u<<22, Swap_Offhand=1u<<23
    };
    struct Frame {
        std::uint32_t keys=0;
        int slot=-1;
        float scroll=0.f;
        float forward=0.f, strafe=0.f;
        bool space_held=false, ctrl_held=false;
        bool ctrl_pressed=false, ctrl_released=false;
        Simulation_Input_Inbox::Look_Basis look{};
        bool pressed(Key key) const noexcept { return (keys & key)!=0; }
        template<class Inventory> void apply_hotbar(Inventory& inv) const {
            if (pressed(Previous)) inv.select_previous();
            if (pressed(Next)) inv.select_next();
            if (scroll>0.5f) inv.select_previous();
            else if (scroll< -0.5f) inv.select_next();
            if (slot>=0 && slot<9) inv.select_index(static_cast<std::size_t>(slot));
        }
    };
    using Clock=std::chrono::steady_clock;
    struct Ride_Levels {
        float forward=0.f, strafe=0.f;
        bool space_held=false, ctrl_held=false;
        float ctrl_held_seconds=0.f;
        Simulation_Input_Inbox::Look_Basis look{};
    };
    struct Ticket { std::uint64_t generation=0; };
    struct Packet {
        Ticket ticket;
        Frame frame;
        std::optional<float> ctrl_released_after;
    };
    enum class Result { Accepted, Stale, Full };
    static constexpr std::size_t capacity=256, drain_budget=64;
    static constexpr auto level_timeout=Simulation_Input_Inbox::continuous_input_timeout;
    [[nodiscard]] Ticket ticket() const { std::lock_guard lock(m_mutex); return {m_generation}; }
    [[nodiscard]] Result post(Ticket token,const Frame& frame,Clock::time_point now=Clock::now()) {
        std::lock_guard lock(m_mutex);
        if(token.generation!=m_generation)return Result::Stale;
        // Use wall time between observations, not the renderer's clamped
        // frame dt (which may already include time counted in a busy pump).
        std::optional<float> release;
        if (m_sample_time && now-*m_sample_time>=level_timeout) m_ctrl_since.reset();
        if (m_ctrl_since && (!frame.ctrl_held || frame.ctrl_released))
            release=std::max(0.f,std::chrono::duration<float>(now-*m_ctrl_since).count());
        else if (frame.ctrl_pressed && frame.ctrl_released && !frame.ctrl_held)
            release=0.f; // a complete tap inside one GLFW pump
        if (!frame.ctrl_held) m_ctrl_since.reset();
        else if (!m_ctrl_since || frame.ctrl_released) m_ctrl_since=now;
        m_sample_time=now;
        m_ride={frame.forward,frame.strafe,frame.space_held,frame.ctrl_held,0.f,frame.look};
        const bool has_command=frame.keys || frame.slot>=0 || frame.scroll>0.5f ||
            frame.scroll < -0.5f || release.has_value();
        if (!has_command)return Result::Accepted;
        if(m_size==capacity)return Result::Full;
        m_frames[(m_head+m_size)%capacity]={token,frame,release}; ++m_size;
        return Result::Accepted;
    }
    [[nodiscard]] Ride_Levels ride_levels(Clock::time_point now=Clock::now()) const {
        std::lock_guard lock(m_mutex);
        if(!m_sample_time || now-*m_sample_time>=level_timeout)return {};
        auto result=m_ride;
        if(m_ctrl_since)result.ctrl_held_seconds=std::max(0.f,std::chrono::duration<float>(now-*m_ctrl_since).count());
        return result;
    }
    [[nodiscard]] std::optional<Packet> take() {
        std::lock_guard lock(m_mutex);
        if(!m_size)return std::nullopt;
        auto result=m_frames[m_head]; m_head=(m_head+1)%capacity; --m_size;
        return result;
    }
    [[nodiscard]] bool current(Ticket token) const { std::lock_guard lock(m_mutex); return token.generation==m_generation; }
    void reset() {
        std::lock_guard lock(m_mutex);
        ++m_generation; m_head=m_size=0;
        m_ride={}; m_ctrl_since.reset(); m_sample_time.reset();
    }
private:
    mutable std::mutex m_mutex;
    std::array<Packet,capacity> m_frames{};
    Ride_Levels m_ride{};
    std::optional<Clock::time_point> m_ctrl_since,m_sample_time;
    std::size_t m_head=0,m_size=0;
    std::uint64_t m_generation=1;
};
#endif
