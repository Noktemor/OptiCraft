#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace OptiCraft {
// Mirror the fixed CPU promotion reservations. Tickets are globally unique;
// stale cancellation can never target a reused slot or a new world.
class Gpu_Promotion_Cancel_Inbox {
public:
    static constexpr std::size_t capacity=2;
    using Batch=std::array<uint64_t,capacity>;
    // World owner only: publish before returning the reservation ticket.
    bool track(uint64_t ticket) {
        if(!ticket)return false;
        std::lock_guard lock(mutex_);
        for(const auto& slot:slots_)if(slot.ticket==ticket)return false;
        for(auto& slot:slots_)if(!slot.ticket){slot={ticket,false};return true;}
        return false;
    }
    // Foreign threads only submit values; no allocation and no world access.
    bool request(uint64_t ticket) {
        if(!ticket)return false;
        std::lock_guard lock(mutex_);
        for(auto& slot:slots_)if(slot.ticket==ticket){slot.canceled=true;return true;}
        return false;
    }
    bool active(uint64_t ticket) const {
        if(!ticket)return false;
        std::lock_guard lock(mutex_);
        for(const auto& slot:slots_)if(slot.ticket==ticket)return !slot.canceled;
        return false;
    }
    bool canceled(uint64_t ticket) const {
        if(!ticket)return false;
        std::lock_guard lock(mutex_);
        for(const auto& slot:slots_)if(slot.ticket==ticket)return slot.canceled;
        return false;
    }
    // Keep requests pending until the owner actually removes the reservation.
    Batch pending() const {
        std::lock_guard lock(mutex_);
        Batch out{};std::size_t i=0;
        for(const auto& slot:slots_)if(slot.canceled)out[i++]=slot.ticket;
        return out;
    }
    void forget(uint64_t ticket) {
        if(!ticket)return;
        std::lock_guard lock(mutex_);
        for(auto& slot:slots_)if(slot.ticket==ticket){slot={};return;}
    }
private:
    struct Slot {uint64_t ticket=0;bool canceled=false;};
    mutable std::mutex mutex_;
    std::array<Slot,capacity> slots_{};
};
} // namespace OptiCraft
