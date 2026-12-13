#pragma once

#include "rendering/vulkan/streaming/GpuWorldCore.h"
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_set>
#include <utility>
#include <vector>

namespace OptiCraft::Vulkan {

// Single world-owner producer / single graphics-owner consumer in the normal
// game, but safe also for concurrent producers. The graphics owner is the only
// thread allowed to mutate VulkanGameChunkFeed or invoke its GPU callbacks.
//
// A reset is a barrier: old-world unloads become redundant and must never be
// applied to a new world. Normal unloads coalesce, but not across generations.
// The 4096-key bound provides a safe fallback: if the producer outruns the
// renderer, request a complete feed rebuild instead of silently dropping an
// eviction (which could leave ghost chunks on the GPU).
class VulkanFeedLifecycleInbox final {
public:
    static constexpr std::size_t maxPendingUnloads = 4096;
    struct Batch final {
        std::uint64_t worldGeneration = 0;
        std::uint64_t revision = 0;
        bool reset = false;
        std::vector<ChunkKey> unloaded;
    };

    VulkanFeedLifecycleInbox() = default;
    VulkanFeedLifecycleInbox(const VulkanFeedLifecycleInbox&) = delete;
    VulkanFeedLifecycleInbox& operator=(const VulkanFeedLifecycleInbox&) = delete;

    // Generation-tagged unload. Late notifications from retired Chunk_Managers
    // must not evict an identically positioned chunk in the next world.
    bool chunkUnloaded(ChunkKey key, std::uint64_t sourceGeneration) {
        std::lock_guard lock(mutex_);
        if (sourceGeneration != generation_) return false;
        ++revision_; // every accepted notification fences earlier world frames
        if (resetPending_) return true;
        try {
            if (!unique_.insert(key).second) return true;
            if (unloads_.size() < maxPendingUnloads) {
                unloads_.push_back(key);
                return true;
            }
        } catch (...) {
            // A failed allocation after insertion must not lose the eviction.
        }
        resetPending_ = true;
        unloads_.clear();
        unique_.clear();
        return true;
    }

    // Compatibility for same-owner sources. Production Game callers must
    // supply their capture-time generation rather than the current one.
    void chunkUnloaded(ChunkKey key) { (void)chunkUnloaded(key, generation()); }

    std::uint64_t resetWorld() {
        // Linearization barrier: an old world's GPU eviction callback must
        // finish before a new generation is made visible to the producer.
        // Normal chunkUnloaded() remains independent of this GPU barrier.
        std::lock_guard drainLock(drainResetMutex_);
        std::lock_guard lock(mutex_);
        ++generation_;
        ++revision_;
        resetPending_ = true;
        unloads_.clear();
        unique_.clear();
        return generation_;
    }

    [[nodiscard]] Batch take() {
        std::lock_guard lock(mutex_);
        Batch batch;
        batch.worldGeneration = generation_;
        batch.revision = revision_;
        batch.reset = std::exchange(resetPending_, false);
        batch.unloaded = std::move(unloads_);
        unloads_.clear();
        unique_.clear();
        return batch;
    }

    // Only called when processing a batch failed. Do not reintroduce commands
    // from a destroyed world. Successful evictions are idempotent at feed level.
    void retry(Batch batch) {
        std::lock_guard lock(mutex_);
        if (batch.worldGeneration != generation_) return;
        if (batch.reset) resetPending_ = true;
        if (resetPending_) {
            unloads_.clear();
            unique_.clear();
            return;
        }
        try {
            std::vector<ChunkKey> merged;
            merged.reserve(batch.unloaded.size() + unloads_.size());
            std::unordered_set<ChunkKey, ChunkKeyHash> seen;
            seen.reserve(batch.unloaded.size() + unloads_.size());
            for (const auto& key : batch.unloaded)
                if (seen.insert(key).second) merged.push_back(key);
            for (const auto& key : unloads_)
                if (seen.insert(key).second) merged.push_back(key);
            if (merged.size() > maxPendingUnloads) {
                resetPending_ = true;
                unloads_.clear();
                unique_.clear();
                return;
            }
            unloads_ = std::move(merged);
            unique_ = std::move(seen);
        } catch (...) {
            resetPending_ = true;
            unloads_.clear();
            unique_.clear();
        }
    }

    [[nodiscard]] std::uint64_t generation() const {
        std::lock_guard lock(mutex_);
        return generation_;
    }
    [[nodiscard]] std::uint64_t revision() const {
        std::lock_guard lock(mutex_);
        return revision_;
    }
    [[nodiscard]] std::size_t pending() const {
        std::lock_guard lock(mutex_);
        return unloads_.size();
    }
private:
    template<class Feed> friend std::uint64_t drainVulkanFeedLifecycle(VulkanFeedLifecycleInbox&, Feed&);
    // Only graphics drains and world resets take this lock. Never hold it in
    // callbacks that post ordinary chunk unloads (those take mutex_ only).
    std::mutex drainResetMutex_;
    mutable std::mutex mutex_;
    std::uint64_t generation_ = 0;
    std::uint64_t revision_ = 0;
    bool resetPending_ = false;
    std::vector<ChunkKey> unloads_;
    std::unordered_set<ChunkKey, ChunkKeyHash> unique_;
};

// Graphics-owner-only application. Failure leaves the batch retryable. A
// VulkanGameChunkFeed eviction is acknowledged only after its callback succeeds.
template<class Feed>
std::uint64_t drainVulkanFeedLifecycle(VulkanFeedLifecycleInbox& inbox, Feed& feed) {
    // Also serializes multiple (accidental) drains: one feed owner at a time.
    std::lock_guard drainLock(inbox.drainResetMutex_);
    auto batch = inbox.take();
    if (!batch.reset && batch.unloaded.empty()) return batch.revision;
    try {
        if (batch.reset) feed.clear();
        for (const auto& key : batch.unloaded) feed.chunkUnloaded(key);
    } catch (...) {
        inbox.retry(std::move(batch));
        throw;
    }
    return batch.revision;
}
} // namespace OptiCraft::Vulkan
