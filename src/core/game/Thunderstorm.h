#pragma once
#include <cstdint>
#include <optional>
#include <glm/glm.hpp>

namespace Thunderstorm {
inline constexpr unsigned bolt_ticks=6;
struct Request {uint64_t sequence=0;uint32_t shape_seed=0;bool directed=false;};
struct Visual {glm::vec3 impact{};uint32_t shape_seed=0;float strength=0.f;};
struct Strike {
    glm::vec3 impact{};
    Request request;
    unsigned age=0,audio_at=1;
    bool sky_visible=false;
    glm::ivec3 listener_cell{};
    float strength()const noexcept {
        if(age>=bolt_ticks)return 0.f;
        // One moderated flash, no repeated bright pulses.
        const float t=1.f-float(age)/float(bolt_ticks);
        return t*t;
    }
};
constexpr uint32_t mix(uint32_t x) noexcept {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}

// Independent from the ordinary precipitation RNG. It never changes the
// existing Rain/Cloudy/Clear decisions; only a newly entered Rain phase can
// receive this overlay. All numbers are authoritative gameplay ticks.
class Clock {
public:
    void reset(uint32_t seed) noexcept {
        seed_=seed;episode_=0;serial_=0;stop();
    }
    void stop() noexcept {remaining_=until_=0;directed_=false;}
    bool active()const noexcept {return remaining_>0;}
    bool directed()const noexcept {return directed_;}
    void entered_rain() noexcept {
        stop();
        const uint32_t k=mix(seed_^mix(++episode_)^0x336643d3u);
        if((k&3u)!=0u)return;
        remaining_=1000+(k>>8)%900u; // 50 to <95 s, ordinary rain remains active
        until_=70+(k>>17)%100u;
    }
    void command() noexcept {
        remaining_=1200;until_=14;directed_=true;
    }
    struct State {std::uint32_t episode,remaining,until;std::uint64_t serial;bool directed;};
    State snapshot()const noexcept{return {episode_,remaining_,until_,serial_,directed_};}
    void restore(State s)noexcept{episode_=s.episode;remaining_=s.remaining;until_=s.until;serial_=s.serial;directed_=s.directed;}
    std::optional<Request> tick(bool rain,bool cycle=true) noexcept {
        if(!rain){stop();return {};}
        if(!active())return {};
        if(cycle&&!--remaining_){stop();return {};}
        if(--until_)return {};
        ++serial_;
        const auto key=mix(seed_^mix(static_cast<uint32_t>(serial_))^mix(episode_)^0x59292f1fu);
        until_=240+key%300u;
        return Request{serial_,key,directed_};
    }
private:
    uint32_t seed_=0,episode_=0,remaining_=0,until_=0;
    uint64_t serial_=0;
    bool directed_=false;
};
}
