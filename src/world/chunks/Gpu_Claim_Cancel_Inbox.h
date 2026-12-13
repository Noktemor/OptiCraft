#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>

// Cross-thread ingress ONLY. It never validates or changes the resident world.
// The single Chunk_Manager owner drains the mailbox and matches BOTH the world
// generation and the unique claim serial before touching the claim map.
// Cancellation is idempotent: multiple failures for the same claim coalesce.
namespace OptiCraft {
class Gpu_Claim_Cancel_Inbox {
public:
    struct Request {
        int x=0,y=0,z=0;
        uint64_t claim=0;
        uint64_t generation=0;
    };
    using Batch=std::unordered_map<uint64_t,Request>;
    static constexpr size_t tickBatchLimit=128;
    struct TickBatch {
        std::array<Request,tickBatchLimit> items{};
        size_t count=0;
    };

    bool submit(int x,int y,int z,uint64_t claim,uint64_t generation) noexcept {
        if(!claim || !generation)return false;
        try {
            std::lock_guard lock(mutex_);
            // The serial is never reused. Retain its first exact identity.
            requests_.try_emplace(claim,Request{x,y,z,claim,generation});
            return true;
        } catch (...) {
            // Cancellation can be sent from a destructor or while handling
            // a GPU failure. Never terminate the game due to mailbox OOM.
            // Owner must conservatively revoke all unbound claims next tick.
            emergencyPrune_.store(true,std::memory_order_release);
            return false;
        }
    }
    // The normal tick has a hard upper bound: a large wave of GPU failures
    // must not turn one Chunk_Manager update into an unbounded cancellation.
    TickBatch take_for_tick() {
        std::lock_guard lock(mutex_);
        TickBatch out;
        while(out.count<tickBatchLimit && !requests_.empty()) {
            auto it=requests_.begin();
            out.items[out.count++]=it->second;
            requests_.erase(it);
        }
        return out;
    }
    // Only for an explicit world-detach/reload barrier.
    Batch take_all() {
        std::lock_guard lock(mutex_);
        Batch out;
        out.swap(requests_);
        return out;
    }
    bool take_emergency_prune() noexcept {
        return emergencyPrune_.exchange(false,std::memory_order_acq_rel);
    }
    size_t pending() const {
        std::lock_guard lock(mutex_);
        return requests_.size();
    }
    // Only during shutdown, after all producers have joined/released callbacks.
    void discard() {
        std::lock_guard lock(mutex_);
        requests_.clear();
    }
private:
    mutable std::mutex mutex_;
    Batch requests_;
    std::atomic<bool> emergencyPrune_{false};
};
} // namespace OptiCraft
