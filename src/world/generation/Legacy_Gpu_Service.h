#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <optional>
#include <new>
#include <utility>

// Control owner may lend one protected Vulkan frame operation to its driver
// lane; simulation may only inspect the service heartbeat.
// The clock is shared by all threads. No GPU handle crosses this boundary.
class Legacy_Gpu_Service {
    using Clock = std::chrono::steady_clock;
    const std::thread::id owner_ = std::this_thread::get_id();
    const bool split_;
    std::atomic<int64_t> last_service_ms_{0};
    static int64_t stamp(Clock::time_point now) noexcept {
        return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    }
public:
    class Loan {
        friend class Legacy_Gpu_Service;
        Loan(const Legacy_Gpu_Service* source,std::thread::id driver) noexcept
            : source_(source),driver_(driver) {}
        const Legacy_Gpu_Service* source_;
        std::thread::id driver_;
    public:
        Loan(const Loan&)=default;
    };
    static constexpr auto timeout = std::chrono::milliseconds(500);
    explicit Legacy_Gpu_Service(bool split) noexcept : split_(split) {}
    bool split() const noexcept { return split_; }
    bool is_owner() const noexcept { return std::this_thread::get_id() == owner_; }
    bool service(Clock::time_point now = Clock::now()) noexcept {
        if (!is_owner()) return false;
        if (split_) last_service_ms_.store(stamp(now), std::memory_order_release);
        return true;
    }
    // The frame's hand-back barrier serializes this lane with the owner.
    // A foreign thread cannot mint a loan or use another world's loan.
    [[nodiscard]] std::optional<Loan> lend_to(std::thread::id driver) const noexcept {
        if(!split_ || !is_owner() || driver==owner_ || driver==std::thread::id{})return {};
        return Loan(this,driver);
    }
    bool recognizes(const Loan& loan) const noexcept {
        return loan.source_==this && std::this_thread::get_id()==loan.driver_;
    }
    bool service(const Loan& loan,Clock::time_point now=Clock::now()) noexcept{
        if(!recognizes(loan))return false;
        last_service_ms_.store(stamp(now),std::memory_order_release);
        return true;
    }
    bool accepting(Clock::time_point now = Clock::now()) const noexcept {
        if (!split_) return true;
        const auto last = last_service_ms_.load(std::memory_order_acquire);
        return last != 0 && stamp(now) - last <= timeout.count();
    }
    void reset() noexcept {
        if (is_owner()) last_service_ms_.store(0, std::memory_order_release);
    }
};

// Caller holds both the generation-job and GPU-pending queue mutexes.
// Publish is allowed to move out a prefix before throwing bad_alloc. Keep
// that entry and its admission credit for retry, never dispatch it again.
template<class Queue, class Publish, class ReleaseCredit>
bool return_legacy_gpu_pending(Queue& pending, Publish publish, ReleaseCredit release_credit) {
    const bool wake = !pending.empty();
    while (!pending.empty()) {
        pending.front().cpu_fallback = true;
        try { publish(std::move(pending.front())); }
        catch (const std::bad_alloc&) { break; }
        pending.pop_front();
        release_credit();
    }
    return wake;
}
