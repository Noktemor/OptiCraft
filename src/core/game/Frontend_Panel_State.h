#pragma once
#include <atomic>
#include <cstdint>
// One world-owner publication of all panel flags. The frontend must never
// dereference a live trader, container session or minimap to route input.
class Frontend_Panel_State final {
public:
    struct Snapshot { bool inventory=false, container=false, minimap=false, expedition=false; };
    void publish(Snapshot s) noexcept {
        bits_.store(std::uint8_t(unsigned(s.inventory) | (unsigned(s.container)<<1) |
            (unsigned(s.minimap)<<2) | (unsigned(s.expedition)<<3)),std::memory_order_release);
    }
    Snapshot read() const noexcept {
        const auto b=bits_.load(std::memory_order_acquire);
        return {bool(b&1),bool(b&2),bool(b&4),bool(b&8)};
    }
private:
    std::atomic<std::uint8_t> bits_{0};
};
