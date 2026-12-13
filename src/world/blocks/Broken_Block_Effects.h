#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>
#include <vector>

// A committed primary edit owns this cursor until all mandatory secondary
// effects finish. Only the simulation owner calls resume/drain.
namespace Broken_Block_Effects {
inline constexpr uint8_t phase_count=10; // falling, TNT, plants, sound, six neighbours

template<class Phase>
bool resume(uint8_t& cursor, Phase&& phase) noexcept {
    try {
        while(cursor<phase_count) {
            if(!phase(cursor)) return false;
            ++cursor;
        }
        return true;
    } catch (...) { return false; }
}

template<class Event,class Apply>
bool drain(std::vector<Event>& events, Apply&& apply) noexcept {
    size_t done=0;
    try {
        while(done<events.size() && apply(events[done])) ++done;
    } catch (...) {} // keep the failing event and its cursor
    // Event moves must not allocate. No callback retains an event reference.
    static_assert(std::is_nothrow_move_assignable_v<Event>);
    events.erase(events.begin(),events.begin()+done);
    return events.empty();
}

// Drop preparation and conservative physics notification precede the edit.
// The prepared publisher is allocation-free and is never kept across ticks.
template<class Prepare,class Notify,class Edit>
bool remove_mount(bool allow_drops, Prepare&& prepare, Notify&& notify, Edit&& edit) {
    std::function<void()> publish;
    if(allow_drops && !prepare(publish)) return false;
    if(!notify() || !edit()) return false;
    if(allow_drops) publish();
    return true;
}
}
