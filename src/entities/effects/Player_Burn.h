#pragma once

#include <algorithm>
#include <cstdint>

// Only the local Survival player's residual contact heat. Direct fire/lava
// and other actors keep their own existing damage and source owners.
namespace Player_Burn {
inline constexpr unsigned pulse_period=20;
inline constexpr unsigned fire_duration=40, lava_duration=80;
static_assert(pulse_period<32);

constexpr unsigned duration(int heat,int strongest_ward) noexcept {
    unsigned base=heat==4?lava_duration:heat==1?fire_duration:0;
    return base*unsigned(100-15*std::clamp(strongest_ward,0,4))/100;
}

struct Advance {
    bool pulse=false;
    bool ignited=false;
    bool expired=false;
};

class State {
public:
    [[nodiscard]] constexpr unsigned remaining() const noexcept { return m_remaining; }
    [[nodiscard]] constexpr unsigned until_pulse() const noexcept { return m_until_pulse; }
    constexpr void clear() noexcept {m_remaining=0;m_until_pulse=0;}

    // A transient attack extends the fire lease without postponing the
    // next already-scheduled pulse. Unlike standing in a heat source,
    // a strike does not own the following simulation tick.
    constexpr bool ignite_strike(int strongest_ward) noexcept {
        const auto lease=duration(1,strongest_ward);
        if(!m_remaining)m_until_pulse=pulse_period;
        const bool extended=lease>m_remaining;
        m_remaining=std::max(m_remaining,lease);
        return extended;
    }

    // One call for a resident, alive, unprotected body in a fixed game step.
    // A source owns the tick even when the existing contact cadence did not
    // admit damage: either direct or lingering, never both. A stronger prior
    // heat (e.g. lava right before fire) is not shortened by contact with fire.
    constexpr Advance advance(int heat,int strongest_ward) noexcept {
        if(const unsigned lease=duration(heat,strongest_ward)) {
            const bool ignited=lease>m_remaining;
            m_remaining=std::max(m_remaining,lease);
            m_until_pulse=pulse_period;
            return {.ignited=ignited};
        }
        if(!m_remaining)return {};
        --m_remaining;
        const bool pulse=--m_until_pulse==0;
        if(m_remaining==0) {
            clear();
            return {.pulse=pulse,.expired=true};
        }
        if(pulse)m_until_pulse=pulse_period;
        return {.pulse=pulse};
    }

    // Versioned by the optional world.json field name, player_burn_v1.
    // A duration that ends before the next pulse is legal (e.g. Ward IV).
    [[nodiscard]] constexpr uint32_t pack() const noexcept {
        return m_remaining ? (uint32_t(m_remaining)<<5)|m_until_pulse : 0u;
    }
    [[nodiscard]] static constexpr State unpack(uint32_t v) noexcept {
        State out;
        const unsigned duration=v>>5, phase=v&31u;
        if(duration&&duration<=lava_duration&&phase&&phase<=pulse_period){
            out.m_remaining=duration;
            out.m_until_pulse=phase;
        }
        return out;
    }
private:
    unsigned m_remaining=0,m_until_pulse=0;
};
}
