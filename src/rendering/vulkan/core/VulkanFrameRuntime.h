#pragma once

#include <vulkan/vulkan.h>
#include "rendering/vulkan/core/DeviceMemoryUsage.h"
#include "rendering/vulkan/core/VulkanDeviceLost.h"
#include "rendering/vulkan/core/VulkanSubmissionFence.h"
#include "rendering/vulkan/core/VulkanPipelineCacheFile.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct GLFWwindow;

namespace OptiCraft::Vulkan {

// A real window/swapchain/frame-submission owner, independent of the OpenGL Game.
// The caller may record compute work before the render pass and graphics commands
// inside it. All framebuffer, sync and command-pool lifetimes are managed here.
// Only one thread calls beginFrame/endFrame; secondary command buffers may be
// recorded concurrently through VulkanParallelDraw's worker-owned pools.
class VulkanFrameRuntime {
public:
    static constexpr uint32_t kFramesInFlight = 2;
    enum class GpuPreference { Auto, Integrated, Discrete };

    struct Frame {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkRenderPass renderPass = VK_NULL_HANDLE;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        VkExtent2D extent{};
        uint32_t imageIndex = UINT32_MAX;
        uint32_t frameSlot = UINT32_MAX;
    };

    VulkanFrameRuntime() = default;
    ~VulkanFrameRuntime();
    VulkanFrameRuntime(const VulkanFrameRuntime&) = delete;
    VulkanFrameRuntime& operator=(const VulkanFrameRuntime&) = delete;

    void initialize(GLFWwindow* window, GpuPreference preference = GpuPreference::Auto,
                    bool enableValidation = false, bool vsync = true);
    // Graphics owner consumes dimensions captured by the GLFW/main-thread owner.
    // Call before beginFrame; no GLFW window queries are needed after initialize.
    void setFramebufferSize(int width, int height) noexcept {
        requestedFbWidth_ = width > 0 ? width : 0;
        requestedFbHeight_ = height > 0 ? height : 0;
    }
    // false when minimized or when the swapchain was recreated. No submission.
    bool beginFrame(Frame& frame);
    bool frameSlotReady() const;
    // Graphics owner, during an open frame. Current slot is already known
    // safe; poll only requested other slots without waiting or resetting.
    uint32_t completedFrameSlots(const Frame& frame,uint32_t requested)const;
    // Exact slot fence handle, only associate after successful endFrame submission.
    VkFence submissionFence(uint32_t slot)const noexcept{return slot<kFramesInFlight?frames_[slot].completed:VK_NULL_HANDLE;}
    void beginColorPass(const Frame& frame, std::array<float, 4> clearColor,
                        bool recordSecondaryDraws = false, bool split = false);
    void resumeColorPass(const Frame& frame, bool secondary = false);
    VkRenderPass resumeRenderPass() const noexcept { return resumePass_; }
    bool supportsDepthPyramid() const noexcept { return firstPass_ && resumePass_; }
    VkImage depthImage(const Frame& frame) const { return depth_.at(frame.imageIndex).image; }
    VkImageView depthView(const Frame& frame) const { return depth_.at(frame.imageIndex).view; }
    void endColorPass(const Frame& frame);
    bool supportsSceneCopy()const noexcept{return sceneCopySupported_;}
    void copySceneForPost(const Frame&,VkImage sample,bool alreadySampled);
    void beginPostColorPass(const Frame&);
    // Ends recording, submits once, presents once, then advances the frame slot.
    void endFrame(const Frame& frame);
    // Recording mutates scene-side state before submit. A failed frame cannot
    // be retried on this backend: the owner must discard it via idle teardown.
    void markFrameFailed() noexcept { frameFailed_ = true; }
    void shutdown() noexcept;
    // Owner-only teardown barrier, with all other queue submitters stopped.
    // Synthetic device-loss signals never authorize destruction.
    void waitForIdleForTeardown() noexcept;

    VkResult observeResult(VkResult result) const noexcept { return health_.observe(result); }
    bool deviceLost() const noexcept { return health_.lost(); }
    void requireDeviceAvailable() const { health_.requireAvailable(); }

    // Explicit opt-in fault injection; does not reset the physical device or
    // issue invalid Vulkan calls. The normal frame boundary handles the latch.
    bool injectDebugDeviceLoss(bool enabled, bool worldLoaded, bool pressed) const noexcept {
        if (!enabled || !worldLoaded || !pressed || deviceLost()) return false;
        observeResult(VK_ERROR_DEVICE_LOST);
        return true;
    }

    VkInstance instance() const noexcept { return instance_; }
    VkPhysicalDevice physicalDevice() const noexcept { return physical_; }
    VkDevice device() const noexcept { return device_; }
    VkPipelineCache pipelineCache()const noexcept{return pipelineCache_.get();}
    VkQueue graphicsQueue() const noexcept { return graphicsQueue_; }
    VkQueue worldgenQueue() const noexcept { return worldgenQueue_ ? worldgenQueue_ : graphicsQueue_; }
    bool separateWorldgenQueue() const noexcept { return worldgenQueue_ != VK_NULL_HANDLE; }
    uint32_t graphicsQueueFamily() const noexcept { return graphicsFamily_; }
    VkRenderPass renderPass() const noexcept { return renderPass_; }
    VkExtent2D extent() const noexcept { return extent_; }
    VkFormat colorFormat() const noexcept { return format_; }
    VkFormat depthFormat() const noexcept { return depthFormat_; }
    bool supportsMultiDrawIndirect() const noexcept { return multiDrawIndirect_; }
    bool supportsIndirectCount() const noexcept { return indirectCount_; }
    const std::string& gpuName() const noexcept { return gpuName_; }
    DeviceMemoryUsage deviceMemoryUsage() const;
    uint64_t framesPresented() const noexcept { return framesPresented_; }
    uint64_t swapchainGeneration() const noexcept { return swapchainGeneration_; }

private:
    friend class VulkanGameMirror;
    // Mirror calls this after proving idle and releasing the scene.
    void destroyIdle() noexcept;
    struct DepthImage {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    struct FrameSync {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkFence completed = VK_NULL_HANDLE;
        mutable VulkanSubmissionFence submission;
    };

    struct PresentSync {
        VkFence fence = VK_NULL_HANDLE;
        mutable VulkanSubmissionFence submission;
    };
    VkResult pollPresentFence(uint32_t imageIndex) const;
    void selectDevice(GpuPreference preference);
    void refreshMemoryBudget();
    void createSwapchain();
    DepthImage createDepthImage() const;
    uint32_t deviceLocalMemoryType(uint32_t allowedBits) const;
    void destroySwapchain() noexcept;
    void recreateSwapchain();
    bool swapchainReadyForRecreation() const;
    bool resizedOrMinimized() const;
    void check(VkResult result, const char* operation) const;
    void requireFrameAvailable() const;
    VkResult pollFrameFence(VkFence fence) const;
    VulkanDeviceHealth health_;

    bool vsync_ = true;
    GLFWwindow* window_ = nullptr; // non-owning; alive until shutdown
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VulkanPipelineCacheFile pipelineCache_;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue worldgenQueue_ = VK_NULL_HANDLE;
    uint32_t graphicsFamily_ = UINT32_MAX;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
    VkPhysicalDeviceMemoryProperties memoryProperties_{};
    VkExtent2D extent_{};
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkRenderPass firstPass_ = VK_NULL_HANDLE, resumePass_ = VK_NULL_HANDLE;
    bool sceneCopySupported_=false,postRecorded_=false;
    bool depthSampled_ = false, splitPending_ = false;
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<DepthImage> depth_;
    std::vector<VkFramebuffer> framebuffers_;
    // Per-image presentation semaphores: a frame fence does not prove that
    // vkQueuePresentKHR has finished waiting on that frame's semaphore.
    std::vector<VkSemaphore> presentReady_;
    std::vector<PresentSync> presentSync_;
    bool surfaceMaintenanceExt_=false,surfaceMaintenanceKhr_=false;
    bool presentFences_=false;
    std::vector<VkFence> imageInFlight_;
    std::array<FrameSync, kFramesInFlight> frames_{};
    uint32_t frameSlot_ = 0;
    uint32_t acquiredImage_ = UINT32_MAX;
    uint64_t framesPresented_ = 0;
    uint64_t swapchainGeneration_ = 0;
    bool frameOpen_ = false;
    mutable bool frameFailed_ = false; // graphics owner only, reset on shutdown
    bool colorPassOpen_ = false;
    bool colorPassRecorded_ = false;
    bool recreateRequested_ = false;
    bool multiDrawIndirect_ = false;
    bool indirectCount_ = false;
    bool memoryBudgetSupported_=false;
    uint32_t memoryBudgetTick_=0;
    DeviceMemoryUsage memoryBudgetSample_{};
    std::array<uint64_t,16> driverHeapBudget_{},driverHeapUsage_{};
    int windowFbWidth_ = 0, windowFbHeight_ = 0; // swapchain creation dimensions
    int requestedFbWidth_ = 0, requestedFbHeight_ = 0; // latest frontend snapshot
    std::string gpuName_;
};

} // namespace OptiCraft::Vulkan
