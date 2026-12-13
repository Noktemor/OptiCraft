#pragma once
#include <exception>
#include <atomic>
#include <vulkan/vulkan.h>
namespace OptiCraft::Vulkan {
class VulkanDeviceLost final : public std::exception {
public:
    const char* what() const noexcept override { return "VK_ERROR_DEVICE_LOST"; }
};
inline void throwIfDeviceLost(VkResult result) {
    if(result==VK_ERROR_DEVICE_LOST) throw VulkanDeviceLost{};
}

// One latch per logical device, shared by graphics and compute owners.
// A later successful/optional call must never erase a reported loss.
class VulkanDeviceHealth final {
public:
    VkResult observe(VkResult result) const noexcept {
        if(result==VK_ERROR_DEVICE_LOST) lost_.store(true,std::memory_order_release);
        return result;
    }
    bool lost() const noexcept { return lost_.load(std::memory_order_acquire); }
    void requireAvailable() const { if(lost()) throw VulkanDeviceLost{}; }
    // Only the owner may reset this at initialization of a new device,
    // after all users of the previous device have been joined.
    void resetForNewDevice() noexcept { lost_.store(false,std::memory_order_release); }
private:
    mutable std::atomic<bool> lost_{false};
};
}
