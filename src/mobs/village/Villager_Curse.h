#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>
#include <string>

namespace Villager_Curse {
enum class Phase : uint8_t { Well=0, Cursed=1, Curing=2 };
inline constexpr float cure_seconds=20.f;
// OptiCraft difficulties: 0 easy, 1 normal, 2 hard. Only a lethal,
// admitted zombie strike may call this decision.
constexpr bool lethal_turn(int difficulty,bool normal_coin) noexcept {
    return difficulty>=2||(difficulty==1&&normal_coin);
}
struct State {
    Phase phase=Phase::Well;
    float seconds=0.f; // Remaining time. Always zero outside Curing.
    bool paid=false; // A real Survival apple was consumed for this active cure.
};

inline bool active(const State& state) noexcept {
    return state.phase==Phase::Cursed||state.phase==Phase::Curing;
}

inline bool valid(const State& state) noexcept {
    switch(state.phase){
        case Phase::Well: case Phase::Cursed: return state.seconds==0.f&&!state.paid;
        case Phase::Curing: return state.seconds>0.f&&state.seconds<=cure_seconds;
    }
    return false;
}

inline bool turn(State& state) noexcept {
    if(state.phase!=Phase::Well||!valid(state))return false;
    state={Phase::Cursed,0.f};
    return true;
}

inline bool start(State& state,bool weak,bool paid=false) noexcept {
    if(!weak||state.phase!=Phase::Cursed||!valid(state))return false;
    state={Phase::Curing,cure_seconds,paid};
    return true;
}

// True exactly once, at the transition. The owner controls the simulation
// clock (e.g. it calls this only on loaded/active villagers).
inline bool step(State& state,float dt) noexcept {
    if(state.phase!=Phase::Curing||!valid(state)||!(dt>0.f)||!std::isfinite(dt))return false;
    // Float accumulation over fixed ticks may leave a few ulps at the limit.
    if(dt>=state.seconds||state.seconds-dt<=0.0001f){state={};return true;}
    state.seconds-=dt;
    return false;
}

inline void write_suffix(std::ostream& out,const State& state){
    if(!valid(state)){out.setstate(std::ios::failbit);return;}
    if(!active(state))return; // identical bytes for every healthy resident
    out<<(state.phase==Phase::Cursed?" curse 1 ":" curse 2 ");
    char value[32];
    const auto end=std::to_chars(value,value+sizeof(value),state.seconds,
                                 std::chars_format::general,std::numeric_limits<float>::max_digits10);
    if(end.ec!=std::errc{}){out.setstate(std::ios::failbit);return;}
    out.write(value,end.ptr-value);
    if(state.paid)out<<" paid";
}

// 'in' is the current row tail after legacy fields/effects, not the save
// stream shared by multiple rows. A malformed suffix never publishes a state.
inline bool read_suffix(std::istream& in,State& state){
    if(in.fail())return false;
    if(!in.eof())in>>std::ws;
    if(in.eof()&&!in.bad()){state={};return true;}
    std::string tag, phase, seconds;
    if(!(in>>std::setw(6)>>tag>>std::setw(3)>>phase>>std::setw(32)>>seconds)
       ||tag!="curse"||(phase!="1"&&phase!="2"))return false;
    float remaining=0.f;
    const auto end=std::from_chars(seconds.data(),seconds.data()+seconds.size(),remaining);
    if(end.ec!=std::errc{}||end.ptr!=seconds.data()+seconds.size())return false;
    if(!in.eof())in>>std::ws;
    bool paid=false;
    if(!in.eof()){
        std::string marker;
        if(phase!="2"||!(in>>std::setw(5)>>marker)||marker!="paid")return false;
        paid=true;
        if(!in.eof())in>>std::ws;
    }
    if(!in.eof()||in.bad())return false;
    const State next{phase=="1"?Phase::Cursed:Phase::Curing,remaining,paid};
    if(!valid(next))return false;
    state=next;
    return true;
}
}
