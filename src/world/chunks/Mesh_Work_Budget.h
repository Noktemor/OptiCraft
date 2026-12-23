#pragma once
#include <cassert>
#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <cmath>

// World-owner only. One credit covers the entire CPU mesh pipeline: immutable
// snapshot, worker, completion queue (including reprioritization) and discard.
// Do not return a credit just because a resident chunk was unloaded or superseded.
class Mesh_Work_Budget {
public:
    static constexpr std::size_t normal_limit = 256;
    static constexpr std::size_t urgent_limit = 64;
    static constexpr std::size_t total_limit = normal_limit + urgent_limit;
    static constexpr std::size_t urgent_drain_limit = 32;
    static constexpr std::size_t urgent_request_limit = 128;

    // Only new work is throttled; an already accepted credit is never revoked.
    // Two independent signals: Linux available RAM and measured owner update time.
    void observe_memory(uint64_t total, uint64_t available) noexcept {
        if (!total || available > total) return;
        constexpr uint64_t MiB = 1ull << 20;
        const auto critical = std::min(total / 8, std::max(total / 32, 128 * MiB));
        const auto low = std::min(total / 4, std::max(total / 16, 384 * MiB));
        // At near exhaustion do not allocate even the reduced batch. Existing
        // credits and completed results are still drained by the owner.
        const auto emergency = std::min(total / 8, std::max(total / 256, 32 * MiB));
        const unsigned wanted = available <= emergency ? 3u : available <= critical ? 2u : available <= low ? 1u : 0u;
        if (wanted > memory_pressure_) memory_pressure_ = wanted;
        else if (wanted < memory_pressure_) {
            const auto recovery = memory_pressure_ == 3 ? emergency : memory_pressure_ == 2 ? critical : low;
            if (available > recovery + recovery / 2) --memory_pressure_;
        }
    }
    void observe_owner_ms(double ms) noexcept {
        if (!std::isfinite(ms) || ms < 0) return;
        if (ms > 20.0) {
            fast_ = 0;
            if (++slow_ >= 2) { time_pressure_ = std::min(2u, time_pressure_ + 1); slow_ = 0; }
        } else if (ms < 8.0) {
            slow_ = 0;
            if (++fast_ >= 8) { if (time_pressure_) --time_pressure_; fast_ = 0; }
        } else slow_ = fast_ = 0;
    }
    [[nodiscard]] bool emergency_memory() const noexcept { return memory_pressure_ == 3; }
    [[nodiscard]] unsigned memory_pressure() const noexcept { return memory_pressure_; }
    [[nodiscard]] unsigned pressure() const noexcept { return std::max(memory_pressure_, time_pressure_); }
    [[nodiscard]] std::size_t normal_capacity() const noexcept { return memory_pressure_ == 3 ? 0 : normal_limit >> pressure(); }
    [[nodiscard]] std::size_t urgent_capacity() const noexcept { return memory_pressure_ == 3 ? 0 : urgent_limit >> memory_pressure_; }
    [[nodiscard]] std::size_t generation_capacity(std::size_t base) const noexcept {
        if (memory_pressure_ == 3) return 0;
        return std::min(base, std::max<std::size_t>(8, base >> pressure()));
    }
    [[nodiscard]] bool can_admit(bool urgent) const noexcept {
        return urgent ? urgent_ < urgent_capacity() : normal_ < normal_capacity();
    }
    void accepted(bool urgent) noexcept {
        assert(can_admit(urgent));
        ++(urgent ? urgent_ : normal_);
    }
    void completed(bool urgent) noexcept {
        auto& count = urgent ? urgent_ : normal_;
        assert(count != 0);
        if (count != 0) --count;
    }
    // Only after invalidating the generation and clearing its queues.
    void reset() noexcept { normal_ = urgent_ = 0; }
    [[nodiscard]] std::size_t outstanding() const noexcept { return normal_ + urgent_; }
private:
    std::size_t normal_ = 0, urgent_ = 0;
    unsigned memory_pressure_ = 0, time_pressure_ = 0, slow_ = 0, fast_ = 0;
};
