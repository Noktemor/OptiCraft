#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>

namespace OptiCraft::Vulkan {
// Cooperative Vulkan worldgen scheduling. Every command buffer remains
// resumable at an exact segment boundary; a queued GPU batch is never revoked.
// Batch sizing uses COMPLETED GPU timestamps / submitted segment count, not
// CPU fence-poll latency. All methods run on the Vulkan owner thread.
class ResumableWorldgenBudget final {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr double frameTargetMs = 16.67;
    static constexpr auto starvationInterval = std::chrono::milliseconds(250);
    static constexpr std::size_t maxBatchSegments = 32;

    void reset(Clock::time_point now) noexcept {
        nextSubmission_ = now;
        lastSubmission_ = now;
        batchLimit_ = 8; // Start with a useful batch; adapt after the first GPU timestamp.
        completedBatches_ = 0;
        forcedBatches_ = 0;
        segmentGpuMs_ = 0.0;
    }
    void setRenderingLoad(double ms, bool granted) noexcept {
        renderMs_ = (std::isfinite(ms) && ms > 0.0) ? ms : -1.0;
        granted_ = granted;
    }
    // Work already begun must not stall for 250 ms between *every* dispatch
    // just because the rotating frame allocator did not grant a NEW job.
    // Continuing while the GPU frame has substantial spare time is different
    // from admitting a new producer; heavy frames still get the long yield.
    bool continuationHasHeadroom() const noexcept {
        return renderMs_ > 0.0 && renderMs_ < frameTargetMs * 0.70;
    }
    bool maySubmit(Clock::time_point now) const noexcept {
        if (now < nextSubmission_) return false;
        const bool overloaded = renderMs_ >= frameTargetMs * 1.035;
        if (!overloaded && (granted_ || continuationHasHeadroom())) return true;
        // Bounded starvation recovery for genuinely GPU-heavy frames.
        return now - lastSubmission_ >= starvationInterval;
    }
    bool forced(Clock::time_point now) const noexcept {
        return maySubmit(now) &&
            (renderMs_ >= frameTargetMs * 1.035 ||
             (!granted_ && !continuationHasHeadroom()));
    }
    std::size_t batchLimit() const noexcept { return batchLimit_; }
    std::size_t completedBatches() const noexcept { return completedBatches_; }
    std::size_t forcedBatches() const noexcept { return forcedBatches_; }
    double estimatedSegmentGpuMs() const noexcept { return segmentGpuMs_; }

    void dispatched(Clock::time_point now, bool forcedBatch) noexcept {
        lastSubmission_ = now;
        if (forcedBatch) ++forcedBatches_;
    }
    void completed(Clock::time_point /*start*/, double measuredGpuMs,
                   std::size_t submittedSegments) noexcept {
        ++completedBatches_;
        const double headroom = renderMs_ > 0.0 ? frameTargetMs - renderMs_ : 5.0;
        const double targetGpuMs = std::clamp(headroom * 0.30, 0.40, 2.50);
        if (submittedSegments && std::isfinite(measuredGpuMs) && measuredGpuMs > 0.0) {
            const double sample = std::clamp(measuredGpuMs / double(submittedSegments), 0.0001, 50.0);
            segmentGpuMs_ = segmentGpuMs_ > 0.0
                ? 0.65 * segmentGpuMs_ + 0.35 * sample : sample;
            const auto desired = std::clamp<std::size_t>(
                std::size_t(std::max(1.0, std::floor(targetGpuMs / segmentGpuMs_))),
                1, maxBatchSegments);
            // Shrink immediately on an expensive GPU batch; increase by at
            // most 2x to avoid overloading a GPU after a single fast sample.
            batchLimit_ = desired > batchLimit_
                ? std::min(desired, batchLimit_ * 2)
                : desired;
            if (measuredGpuMs > targetGpuMs * 1.35)
                batchLimit_ = std::min(batchLimit_, std::max<std::size_t>(1, submittedSegments / 2));
        }
        if (headroom <= 0.0) batchLimit_ = 1;
        // A completed fence already proves the last slice has finished.
        // An unconditional GPU-time-sized cooldown used to add idle frames
        // even with 7+ ms of renderer headroom. Yield only when overloaded.
        const auto now = Clock::now();
        const double cooldownMs = headroom <= 0.0
            ? ((std::isfinite(measuredGpuMs) && measuredGpuMs > 0.0)
                   ? std::clamp(measuredGpuMs * 0.5, 0.5, 8.0) : 0.5)
            : 0.0;
        nextSubmission_ = now + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double, std::milli>(cooldownMs));
    }

private:
    bool granted_ = true;
    double renderMs_ = -1.0;
    double segmentGpuMs_ = 0.0;
    std::size_t batchLimit_ = 8, completedBatches_ = 0, forcedBatches_ = 0;
    Clock::time_point nextSubmission_{}, lastSubmission_{};
};
} // namespace OptiCraft::Vulkan
