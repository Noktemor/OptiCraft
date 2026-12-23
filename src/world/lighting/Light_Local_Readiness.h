#pragma once
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace Light_Local_Readiness {
// No overlapping queued work was found within a bounded inspection.
// Ready is a scheduling fact for the current revision, not an optical proof.
enum class State:uint8_t {Ready,Pending,Unknown};
constexpr State merge(State a,State b)noexcept{
    if(a==State::Pending||b==State::Pending)return State::Pending;
    if(a==State::Unknown||b==State::Unknown)return State::Unknown;
    return State::Ready;
}
struct Pair{State block=State::Ready,sky=State::Ready;};
constexpr bool postpone(Pair p,bool has_sky)noexcept{
    // A usable channel still deserves its independent certificate.
    return p.block==State::Pending&&(!has_sky||p.sky==State::Pending);
}
constexpr bool near(int a,int b,int radius)noexcept{
    const int64_t d=int64_t(a)-b;return d>=-int64_t(radius)&&d<=radius;
}
template<class Range,class Predicate>
State bounded(const Range& range,size_t& budget,Predicate&& pred)noexcept{
    for(const auto& item:range){
        if(!budget)return State::Unknown;
        --budget;if(pred(item))return State::Pending;
    }
    return State::Ready;
}
}
