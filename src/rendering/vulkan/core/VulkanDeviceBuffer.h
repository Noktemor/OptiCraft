#pragma once

#include <vulkan/vulkan.h>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <span>

namespace OptiCraft::Vulkan {
struct DeviceMemoryUsage;
class VulkanBufferError : public std::runtime_error {
public:
    VulkanBufferError(VkResult result,const char* action):std::runtime_error(std::string(action)+" failed, VkResult="+std::to_string(result)),result(result){}
    VkResult result;
};

// VkDeviceMemory-owned persistent buffer. Creation is rare (startup/rebuild),
// never performed for an individual chunk or draw. The caller owns GPU lifetime:
// release this only after all referencing submissions have completed.
class VulkanDeviceBuffer {
public:
    VulkanDeviceBuffer() = default;
    ~VulkanDeviceBuffer() { destroy(); }
    VulkanDeviceBuffer(const VulkanDeviceBuffer&) = delete;
    VulkanDeviceBuffer& operator=(const VulkanDeviceBuffer&) = delete;
    VulkanDeviceBuffer(VulkanDeviceBuffer&& other) noexcept;
    VulkanDeviceBuffer& operator=(VulkanDeviceBuffer&& other) noexcept;

    void create(VkPhysicalDevice physical, VkDevice device, VkDeviceSize bytes,
                VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
                VkMemoryPropertyFlags preferred = 0, const DeviceMemoryUsage* optionalBudget = nullptr, bool reclaim = false);
    void destroy() noexcept;
    // For HOST_VISIBLE buffers; flushes only affected noncoherent atoms.
    void write(VkDeviceSize offset, const void* bytes, VkDeviceSize size);
    // Copy adjacent immutable spans in order, flush the combined range once.
    void writeSegments(VkDeviceSize offset,std::span<const std::span<const std::byte>> spans);
    // Readback only AFTER the GPU submission fence has signalled. Invalidates
    // the affected noncoherent atom range before accessing mapped memory.
    void read(VkDeviceSize offset, void* destination, VkDeviceSize bytes) const;
    [[nodiscard]] VkBuffer buffer() const noexcept { return buffer_; }
    [[nodiscard]] VkDeviceSize size() const noexcept { return size_; }
    [[nodiscard]] VkDeviceSize allocationBytes() const noexcept {return allocationSize_;}
    [[nodiscard]] uint32_t heapIndex() const noexcept {return heapIndex_;}
    [[nodiscard]] explicit operator bool() const noexcept { return buffer_ != VK_NULL_HANDLE; }
private:
    void flushMappedWrite(VkDeviceSize offset,VkDeviceSize bytes);
    VkDevice device_ = VK_NULL_HANDLE;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkDeviceSize size_ = 0;
    VkDeviceSize allocationSize_ = 0;
    VkDeviceSize atomSize_ = 1;
    VkMemoryPropertyFlags memoryFlags_ = 0;
    uint32_t heapIndex_ = UINT32_MAX;
    void* mapping_ = nullptr;
};

} // namespace OptiCraft::Vulkan
