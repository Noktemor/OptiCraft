#pragma once

namespace Pig_Boost {
// Authoritative mounted-physics ticks, not render frames or key repeats.
// Nothing in this short live pulse enters a world or Pig checkpoint.
inline constexpr unsigned duration_ticks=80;
inline constexpr float peak_gain=.60f;

struct Step {
    unsigned tick=0;
    float scale=1.f;
    bool ended=false;
    bool cancelled=false;
};
class Pulse {
public:
    constexpr bool active()const noexcept {return elapsed_<duration_ticks;}
    constexpr bool start() noexcept {
        if(active())return false;
        elapsed_=0;return true;
    }
    constexpr void cancel() noexcept {elapsed_=duration_ticks;}
    constexpr Step advance(bool eligible) noexcept {
        if(!active())return {};
        if(!eligible){cancel();return {0,1.f,false,true};}
        const unsigned n=++elapsed_;
        const float u=float(n)/float(duration_ticks);
        return {n,1.f+peak_gain*4.f*u*(1.f-u),!active(),false};
    }
private:
    unsigned elapsed_=duration_ticks;
};
}
