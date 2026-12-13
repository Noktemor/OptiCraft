#pragma once
#include <chrono>
#include <mutex>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

namespace OptiCraft::Vulkan {
// Split the Chunk_Manager producer callback from GPU-owned runtime state.
// The callback captures no OwnedWorldRuntime, Chunk_Manager, Vulkan handles or
// raw queue pointer. Its only side effect is an enqueue on a bounded queue.
// Closing is a revocation: it prevents new admissions, while the queue's own
// shutdown drains/cancels work accepted just before the close.
// RequestQueue::try_enqueue must itself be thread safe.
template<class Request, class RequestQueue>
class GpuOwnedAdmissionBridge final {
public:
    class State final {
    public:
        explicit State(std::weak_ptr<RequestQueue> queue) noexcept : queue_(std::move(queue)) {}
        // A grant is a NUMBER of admissions, not a boolean. Concurrent CPU
        // offers must not exceed the most recently sampled GPU slot budget.
        using Clock = std::chrono::steady_clock;
        static constexpr auto grant_timeout = std::chrono::milliseconds(500);
        // The grant and its deadline are one transaction. The lock is never
        // held across queue operations, GPU calls or preparation work.
        void publish(uint32_t credits) noexcept {
            std::lock_guard lock(mutex_);
            credits_=credits;
            expires_=Clock::now()+grant_timeout;
        }
        void close() noexcept { publish(0); }
        bool open() const noexcept { return remaining()!=0; }
        uint32_t remaining() const noexcept {
            std::lock_guard lock(mutex_);
            return Clock::now()<expires_ ? credits_ : 0;
        }
    private:
        friend class GpuOwnedAdmissionBridge;
        bool reserve() noexcept {
            // Simulation must never wait for the graphics budget publisher.
            std::unique_lock lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock())return false;
            if(!credits_ || Clock::now()>=expires_)return false;
            --credits_;
            return true;
        }
        const std::weak_ptr<RequestQueue> queue_;
        mutable std::mutex mutex_;
        uint32_t credits_=0;
        Clock::time_point expires_{};
    };
    using Handle = std::shared_ptr<State>;

    static Handle bind(const std::shared_ptr<RequestQueue>& queue) {
        return std::make_shared<State>(std::weak_ptr<RequestQueue>(queue));
    }

    static std::function<bool(const Request&)> callback(const Handle& state) {
        const std::weak_ptr<State> weak = state;
        return [weak](const Request& request) noexcept -> bool {
            auto live = weak.lock();
            if (!live) return false;
            // Reserve a credit atomically: six simultaneous offers cannot
            // turn a single free GPU slot into six accepted claims. Credits
            // spent on a rejected enqueue are intentionally not refunded;
            // the next owner-side budget refresh replenishes them. This
            // avoids a stale callback refunding a newly revoked generation.
            if(!live->reserve())return false;
            auto queue=live->queue_.lock();
            if (!queue) return false;
            try { return queue->try_enqueue(request); }
            catch (...) { return false; }
        };
    }
};
} // namespace OptiCraft::Vulkan
