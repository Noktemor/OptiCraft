#pragma once
#include <chrono>
#include <vulkan/vulkan.h>

namespace OptiCraft::Vulkan {
// Graphics-owner state (or a joined recording worker). Logical job completion
// and the lifetime of a successful queue submission are separate facts.
class VulkanSubmissionFence final {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto activeDeadline = std::chrono::seconds(10);
    static constexpr uint64_t retireSliceNs = 250'000'000;
    bool pending() const noexcept { return pending_; }
    bool timedOut() const noexcept { return timedOut_; }
    void submitted(Clock::time_point now) noexcept {
        pending_ = true; timedOut_ = false; submittedAt_ = now;
    }
    static constexpr bool retirementProved(VkResult result) noexcept {
        return result == VK_SUCCESS || result == VK_ERROR_DEVICE_LOST;
    }
    VkResult observe(VkResult result, Clock::time_point now) noexcept {
        if (retirementProved(result)) pending_ = false;
        if (pending_ && (result == VK_NOT_READY || result == VK_TIMEOUT) &&
            (timedOut_ || now - submittedAt_ >= activeDeadline)) {
            timedOut_ = true;
            return VK_TIMEOUT;
        }
        return result;
    }
private:
    bool pending_ = false, timedOut_ = false;
    Clock::time_point submittedAt_{};
};
}
