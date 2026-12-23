#include "OptiCraft_Version.h"
#include <cstdlib>
#include <cstdio>
#include <thread>
#include "rendering/vulkan/core/VulkanSubmissionFence.h"
#include <chrono>
#include <fstream>
#include <string_view>
#include "rendering/vulkan/core/VulkanAllocationLedger.h"
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/core/VulkanDeviceLost.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace OptiCraft::Vulkan {
namespace {
template <typename T, typename Enumerate>
std::vector<T> enumerate(Enumerate&& query, const char* what) {
    for (;;) {
        uint32_t capacity = 0;
        VkResult result = query(&capacity, nullptr);
        if (result != VK_SUCCESS)
            throw std::runtime_error(std::string(what) + ": count failed " + std::to_string(result));
        if (!capacity) return {};
        std::vector<T> entries(capacity);
        uint32_t written = capacity;
        result = query(&written, entries.data());
        if (result == VK_INCOMPLETE) continue; // list grew, re-query capacity
        if (result != VK_SUCCESS)
            throw std::runtime_error(std::string(what) + ": enumerate failed " + std::to_string(result));
        entries.resize(written);
        return entries;
    }
}

bool hasExtension(VkPhysicalDevice gpu, const char* required) {
    const auto available = enumerate<VkExtensionProperties>(
        [gpu](uint32_t* count, VkExtensionProperties* props) {
            return vkEnumerateDeviceExtensionProperties(gpu, nullptr, count, props);
        }, "vkEnumerateDeviceExtensionProperties");
    return std::any_of(available.begin(), available.end(), [required](const auto& p) {
        return std::strcmp(p.extensionName, required) == 0;
    });
}

VkSurfaceFormatKHR chooseFormat(const std::vector<VkSurfaceFormatKHR>& choices) {
    if (choices.empty()) throw std::runtime_error("GPU has no swapchain surface formats");
    if (choices.size() == 1 && choices[0].format == VK_FORMAT_UNDEFINED)
        return {VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (const auto& f : choices)
        if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            return f;
    for (const auto& f : choices)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            return f;
    return choices[0];
}

VKAPI_ATTR VkBool32 VKAPI_CALL validationCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
        std::cerr << "[Vulkan validation] " << (data && data->pMessage ? data->pMessage : "unknown") << '\n';
    return VK_FALSE;
}

VkCompositeAlphaFlagBitsKHR chooseAlpha(VkCompositeAlphaFlagsKHR supported) {
    for (VkCompositeAlphaFlagBitsKHR mode : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
        if (supported & mode) return mode;
    throw std::runtime_error("GPU has no supported swapchain composite alpha mode");
}
} // namespace

void VulkanFrameRuntime::check(VkResult result, const char* operation) const {
    observeResult(result);
    throwIfDeviceLost(result);
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed, VkResult=" + std::to_string(result));
}

void VulkanFrameRuntime::requireFrameAvailable() const {
    requireDeviceAvailable();
    if (frameFailed_) throw std::runtime_error("Vulkan frame transaction failed; backend teardown required");
}

VkResult VulkanFrameRuntime::pollFrameFence(VkFence fence) const {
    const auto result = observeResult(vkGetFenceStatus(device_, fence));
    // Only successful queue submissions start the watchdog. A fence reset
    // followed by a failed submit must never be interpreted as pending work.
    for (const auto& sync : frames_) {
        if (sync.completed == fence) {
            const auto status = sync.submission.observe(result, VulkanSubmissionFence::Clock::now());
            if (status == VK_TIMEOUT && sync.submission.timedOut())
                throw std::runtime_error("Vulkan frame submission exceeded 10 seconds; backend teardown required");
            return status;
        }
    }
    throw std::logic_error("Unknown Vulkan frame fence");
}

VulkanFrameRuntime::~VulkanFrameRuntime() { shutdown(); }

void VulkanFrameRuntime::initialize(GLFWwindow* window, GpuPreference preference, bool enableValidation, bool vsync) {
    if (!window || instance_ != VK_NULL_HANDLE)
        throw std::invalid_argument("VulkanFrameRuntime requires a new GLFW_NO_API window");
    health_.resetForNewDevice();
    frameFailed_ = false;
    window_ = window;
    vsync_ = vsync;
    try {
        if (!glfwVulkanSupported()) throw std::runtime_error("GLFW cannot find a Vulkan loader/driver");
        uint32_t extensionCount = 0;
        const char** required = glfwGetRequiredInstanceExtensions(&extensionCount);
        if (!required || !extensionCount) throw std::runtime_error("GLFW Vulkan instance extensions unavailable");
        std::vector<const char*> extensions(required, required + extensionCount);
        const auto instanceExtensions = enumerate<VkExtensionProperties>(
            [](uint32_t* n, VkExtensionProperties* p) {
                return vkEnumerateInstanceExtensionProperties(nullptr, n, p);
            }, "vkEnumerateInstanceExtensionProperties");
        const auto supportsInstance=[&](const char* name){
            return std::any_of(instanceExtensions.begin(), instanceExtensions.end(),[&](const auto& ext){
                return std::strcmp(ext.extensionName,name)==0;
            });
        };
        const auto enableInstance=[&](const char* name){
            if (std::none_of(extensions.begin(),extensions.end(),[&](const char* ext){return std::strcmp(ext,name)==0;}))
                extensions.push_back(name);
        };
#if defined(VK_EXT_swapchain_maintenance1)
        const char* presentFenceMode=std::getenv("OPTICRAFT_VULKAN_PRESENT_FENCES");
        if ((!presentFenceMode || std::string_view(presentFenceMode)!="0") &&
            supportsInstance(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) {
            surfaceMaintenanceExt_=supportsInstance(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
#if defined(VK_KHR_swapchain_maintenance1)
            surfaceMaintenanceKhr_=supportsInstance(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
#endif
            if(surfaceMaintenanceExt_ || surfaceMaintenanceKhr_)
                enableInstance(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
            if(surfaceMaintenanceExt_)enableInstance(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
#if defined(VK_KHR_swapchain_maintenance1)
            if(surfaceMaintenanceKhr_)enableInstance(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
#endif
        }
#endif
        const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
        if (enableValidation) {
            if (!supportsInstance(VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
                throw std::runtime_error("--validation requires VK_EXT_debug_utils");
            enableInstance(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            const auto available = enumerate<VkLayerProperties>(
                [](uint32_t* n, VkLayerProperties* p) { return vkEnumerateInstanceLayerProperties(n, p); },
                "vkEnumerateInstanceLayerProperties");
            if (std::none_of(available.begin(), available.end(), [](const auto& layer) {
                    return std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0;
                })) throw std::runtime_error("--validation requested but VK_LAYER_KHRONOS_validation is absent");
        }
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "OptiCraft " OPTICRAFT_VERSION_TEXT;
        app.applicationVersion = VK_MAKE_VERSION(OPTICRAFT_VERSION_MAJOR, OPTICRAFT_VERSION_MINOR, OPTICRAFT_VERSION_PATCH);
        app.pEngineName = "OptiCraft";
        app.engineVersion = VK_MAKE_VERSION(0, 14, 0);
        app.apiVersion = VK_API_VERSION_1_2;
        VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        create.pApplicationInfo = &app;
        create.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        create.ppEnabledExtensionNames = extensions.data();
        create.enabledLayerCount = enableValidation ? 1u : 0u;
        create.ppEnabledLayerNames = enableValidation ? layers : nullptr;
        check(vkCreateInstance(&create, nullptr, &instance_), "vkCreateInstance");
        if (enableValidation) {
            auto createMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
            if (!createMessenger) throw std::runtime_error("vkCreateDebugUtilsMessengerEXT unavailable");
            VkDebugUtilsMessengerCreateInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                   VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            info.pfnUserCallback = validationCallback;
            check(createMessenger(instance_, &info, nullptr, &debugMessenger_),
                  "vkCreateDebugUtilsMessengerEXT");
        }
        check(glfwCreateWindowSurface(instance_, window_, nullptr, &surface_), "glfwCreateWindowSurface");
        selectDevice(preference);

        for (auto& f : frames_) {
            VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            pool.queueFamilyIndex = graphicsFamily_;
            pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            check(vkCreateCommandPool(device_, &pool, nullptr, &f.commandPool), "vkCreateCommandPool");
            VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            alloc.commandPool = f.commandPool;
            alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            alloc.commandBufferCount = 1;
            check(vkAllocateCommandBuffers(device_, &alloc, &f.commandBuffer), "vkAllocateCommandBuffers");
            VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            check(vkCreateSemaphore(device_, &sem, nullptr, &f.acquired), "vkCreateSemaphore(acquire)");
            VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            check(vkCreateFence(device_, &fence, nullptr, &f.completed), "vkCreateFence");
        }
        // Initialization is still on the platform/main thread. Subsequent
        // frames receive framebuffer dimensions from the frontend.
        int width = 0, height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        setFramebufferSize(width, height);
        createSwapchain();
    } catch (...) { shutdown(); throw; }
}

void VulkanFrameRuntime::selectDevice(GpuPreference preference) {
    auto devices = enumerate<VkPhysicalDevice>(
        [this](uint32_t* n, VkPhysicalDevice* p) { return vkEnumeratePhysicalDevices(instance_, n, p); },
        "vkEnumeratePhysicalDevices");
    VkPhysicalDevice best = VK_NULL_HANDLE;
    uint32_t bestFamily = UINT32_MAX;
    int bestScore = -1;
    VkPhysicalDeviceFeatures bestFeatures{};
    for (VkPhysicalDevice gpu : devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(gpu, &properties);
        // Explicit software-device override for headless integration tests.
        // Normal selection continues to exclude CPU Vulkan implementations.
        const char* software=std::getenv("OPTICRAFT_VULKAN_ALLOW_SOFTWARE");
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU &&
            !(software && std::string_view(software)=="1")) continue;
        if (VK_VERSION_MAJOR(properties.apiVersion) < 1 ||
            (VK_VERSION_MAJOR(properties.apiVersion) == 1 && VK_VERSION_MINOR(properties.apiVersion) < 2))
            continue;
        if (preference == GpuPreference::Integrated &&
            properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) continue;
        if (preference == GpuPreference::Discrete &&
            properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) continue;
        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(gpu, &features);
        if (!features.drawIndirectFirstInstance || !hasExtension(gpu, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface_, &caps) != VK_SUCCESS ||
            !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) continue;
        auto formats = enumerate<VkSurfaceFormatKHR>(
            [this, gpu](uint32_t* n, VkSurfaceFormatKHR* f) {
                return vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface_, n, f);
            }, "vkGetPhysicalDeviceSurfaceFormatsKHR");
        auto present = enumerate<VkPresentModeKHR>(
            [this, gpu](uint32_t* n, VkPresentModeKHR* m) {
                return vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface_, n, m);
            }, "vkGetPhysicalDeviceSurfacePresentModesKHR");
        if (formats.empty() || present.empty()) continue;
        uint32_t nFamilies = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nFamilies, nullptr);
        std::vector<VkQueueFamilyProperties> families(nFamilies);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nFamilies, families.data());
        for (uint32_t i = 0; i < nFamilies; ++i) {
            if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) ||
                !(families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) || !families[i].queueCount) continue;
            VkBool32 supportsPresent = VK_FALSE;
            if (vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface_, &supportsPresent) != VK_SUCCESS ||
                !supportsPresent) continue;
            const bool integrated = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
            const bool discrete = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            int score = (discrete ? 300 : integrated ? 200 : 100);
            if (preference == GpuPreference::Integrated) score += integrated ? 1000 : 0;
            if (preference == GpuPreference::Discrete) score += discrete ? 1000 : 0;
            if (score > bestScore) {
                best = gpu;
                bestFamily = i;
                bestScore = score;
                bestFeatures = features;
            }
        }
    }
    if (!best) throw std::runtime_error(
        "No Vulkan 1.2 GPU with graphics+compute+present queue, swapchain and drawIndirectFirstInstance");
    physical_ = best;
    graphicsFamily_ = bestFamily;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical_, &props);
    gpuName_ = props.deviceName;
    multiDrawIndirect_ = bestFeatures.multiDrawIndirect == VK_TRUE;
    vkGetPhysicalDeviceMemoryProperties(physical_, &memoryProperties_);
    for (const VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT,
                                  VK_FORMAT_D16_UNORM}) {
        VkFormatProperties available{};
        vkGetPhysicalDeviceFormatProperties(physical_, format, &available);
        if (available.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            depthFormat_ = format;
            VkImageFormatProperties sampledProps{};
            depthSampled_ = format != VK_FORMAT_D24_UNORM_S8_UINT &&
                (available.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) &&
                vkGetPhysicalDeviceImageFormatProperties(physical_,format,VK_IMAGE_TYPE_2D,
                    VK_IMAGE_TILING_OPTIMAL,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
                    0,&sampledProps)==VK_SUCCESS;
            break;
        }
    }
    if (depthFormat_ == VK_FORMAT_UNDEFINED)
        throw std::runtime_error("Selected Vulkan GPU has no supported depth attachment format");
    const float priorities[] = {1.0f, 0.25f};
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = graphicsFamily_;
    queue.queueCount = 1;
    queue.pQueuePriorities = priorities;
    VkPhysicalDeviceFeatures enabled{};
    enabled.drawIndirectFirstInstance = VK_TRUE;
    enabled.multiDrawIndirect = bestFeatures.multiDrawIndirect;
    VkPhysicalDeviceVulkan12Features supported12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceFeatures2 supported{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    supported.pNext = &supported12;
#if defined(VK_EXT_swapchain_maintenance1)
    const char* presentFenceExtension=nullptr;
#if defined(VK_KHR_swapchain_maintenance1)
    if(surfaceMaintenanceKhr_ && hasExtension(physical_,VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME))
        presentFenceExtension=VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
#endif
    if(!presentFenceExtension && surfaceMaintenanceExt_ &&
        hasExtension(physical_,VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME))
        presentFenceExtension=VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT presentFeature{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT};
    if(presentFenceExtension)supported12.pNext=&presentFeature;
#endif
    vkGetPhysicalDeviceFeatures2(physical_, &supported);
    VkPhysicalDeviceVulkan12Features enabled12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    indirectCount_ = multiDrawIndirect_ && supported12.drawIndirectCount;
    enabled12.drawIndirectCount = indirectCount_ ? VK_TRUE : VK_FALSE;
    // Same family => no queue-family ownership transfers. The timeline in
    // material worldgen orders private base work and graphics-side overlays.
    uint32_t familyCount=0;vkGetPhysicalDeviceQueueFamilyProperties(physical_,&familyCount,nullptr);
    std::vector<VkQueueFamilyProperties> queueFamilies(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_,&familyCount,queueFamilies.data());
    const bool separateCompute=supported12.timelineSemaphore && queueFamilies.at(graphicsFamily_).queueCount>=2;
    if(separateCompute){queue.queueCount=2;enabled12.timelineSemaphore=VK_TRUE;}

    memoryBudgetSupported_=hasExtension(physical_,VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    if(memoryBudgetSupported_)extensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
#if defined(VK_EXT_swapchain_maintenance1)
    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT enabledPresent{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT};
    presentFences_=presentFenceExtension && presentFeature.swapchainMaintenance1;
    if(presentFences_){
        enabledPresent.swapchainMaintenance1=VK_TRUE;
        enabled12.pNext=&enabledPresent;
        extensions.push_back(presentFenceExtension);
    }
#endif
    VkDeviceCreateInfo create{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    create.queueCreateInfoCount = 1;
    create.pQueueCreateInfos = &queue;
    create.pEnabledFeatures = &enabled;
    create.pNext = &enabled12;
    create.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create.ppEnabledExtensionNames = extensions.data();
    check(vkCreateDevice(physical_, &create, nullptr, &device_), "vkCreateDevice");
    pipelineCache_.open(physical_,device_);
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
    if (!graphicsQueue_) throw std::runtime_error("No Vulkan graphics queue returned");
    if(separateCompute)vkGetDeviceQueue(device_,graphicsFamily_,1,&worldgenQueue_);
    std::cout<<"[Vulkan] Worldgen queue: "<<(worldgenQueue_?"independent same-family timeline":"shared, bounded scheduler")<<'\n';
    std::cout<<"[Vulkan] Swapchain retirement: "<<(presentFences_?"presentation fences":"core compatibility")<<'\n';
    refreshMemoryBudget();
}

void VulkanFrameRuntime::refreshMemoryBudget(){
    if(!memoryBudgetSupported_)return;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    props.pNext=&budget;
    // All allocations and admissions run on the owner thread. Sample before
    // the driver query so intervening growth is conservatively charged.
    memoryBudgetSample_=trackedMemory(device_);
    vkGetPhysicalDeviceMemoryProperties2(physical_,&props);
    for(uint32_t i=0;i<16;++i){driverHeapBudget_[i]=budget.heapBudget[i];driverHeapUsage_[i]=budget.heapUsage[i];}
}
DeviceMemoryUsage VulkanFrameRuntime::deviceMemoryUsage() const {
    auto usage=trackedMemory(device_);
    return memoryBudgetSupported_?withDriverBudget(usage,memoryBudgetSample_,driverHeapBudget_,driverHeapUsage_):usage;
}

uint32_t VulkanFrameRuntime::deviceLocalMemoryType(uint32_t allowedBits) const {
    for (uint32_t i = 0; i < memoryProperties_.memoryTypeCount; ++i)
        if ((allowedBits & (1u << i)) &&
            (memoryProperties_.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            return i;
    throw std::runtime_error("No Vulkan device-local memory type for depth image");
}

VulkanFrameRuntime::DepthImage VulkanFrameRuntime::createDepthImage() const {
    DepthImage image{};
    try {
        VkImageCreateInfo create{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        create.imageType = VK_IMAGE_TYPE_2D;
        create.format = depthFormat_;
        create.extent = {extent_.width, extent_.height, 1};
        create.mipLevels = 1;
        create.arrayLayers = 1;
        create.samples = VK_SAMPLE_COUNT_1_BIT;
        create.tiling = VK_IMAGE_TILING_OPTIMAL;
        create.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if(depthSampled_) create.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        create.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(device_, &create, nullptr, &image.image), "vkCreateImage(depth)");
        VkMemoryRequirements required{};
        vkGetImageMemoryRequirements(device_, image.image, &required);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = required.size;
        alloc.memoryTypeIndex = deviceLocalMemoryType(required.memoryTypeBits);
        check(allocateTrackedMemory(physical_,device_,alloc,image.memory), "vkAllocateMemory(depth)");
        check(vkBindImageMemory(device_, image.image, image.memory, 0), "vkBindImageMemory(depth)");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = depthFormat_;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (depthFormat_ == VK_FORMAT_D24_UNORM_S8_UINT)
            view.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        check(vkCreateImageView(device_, &view, nullptr, &image.view), "vkCreateImageView(depth)");
    } catch (...) {
        if (image.view) vkDestroyImageView(device_, image.view, nullptr);
        if (image.image) vkDestroyImage(device_, image.image, nullptr);
        if (image.memory) freeTrackedMemory(device_,image.memory);
        throw;
    }
    return image;
}

void VulkanFrameRuntime::createSwapchain() {
    if (!device_ || !window_ || swapchain_) throw std::logic_error("Invalid swapchain creation state");
    const int width = requestedFbWidth_, height = requestedFbHeight_;
    if (width <= 0 || height <= 0) return; // minimized, retry when drawable
    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps),
          "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    const auto formats = enumerate<VkSurfaceFormatKHR>(
        [this](uint32_t* n, VkSurfaceFormatKHR* f) {
            return vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, n, f);
        }, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    const VkSurfaceFormatKHR selected = chooseFormat(formats);
    windowFbWidth_ = width;
    windowFbHeight_ = height;
    if (caps.currentExtent.width != UINT32_MAX) extent_ = caps.currentExtent;
    else {
        extent_.width = std::clamp(static_cast<uint32_t>(width),
                                   caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp(static_cast<uint32_t>(height),
                                    caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!extent_.width || !extent_.height) return;
    const uint32_t imageCount = caps.maxImageCount
        ? std::min(std::max(caps.minImageCount + 1, kFramesInFlight), caps.maxImageCount)
        : std::max(caps.minImageCount + 1, kFramesInFlight);
    VkSwapchainCreateInfoKHR create{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    create.surface = surface_;
    create.minImageCount = imageCount;
    create.imageFormat = selected.format;
    create.imageColorSpace = selected.colorSpace;
    create.imageExtent = extent_;
    create.imageArrayLayers = 1;
    VkFormatProperties postFormat{};
    vkGetPhysicalDeviceFormatProperties(physical_,selected.format,&postFormat);
    constexpr VkFormatFeatureFlags sampleFeatures=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    sceneCopySupported_=(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_SRC_BIT)&&
        (postFormat.optimalTilingFeatures&sampleFeatures)==sampleFeatures;
    create.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
        (sceneCopySupported_?VK_IMAGE_USAGE_TRANSFER_SRC_BIT:0u);
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    create.preTransform = caps.currentTransform;
    create.compositeAlpha = chooseAlpha(caps.supportedCompositeAlpha);
    create.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync_) {
        const auto modes = enumerate<VkPresentModeKHR>([this](uint32_t* n,VkPresentModeKHR* m){
            return vkGetPhysicalDeviceSurfacePresentModesKHR(physical_,surface_,n,m);
        }, "vkGetPhysicalDeviceSurfacePresentModesKHR");
        for (auto preferred : {VK_PRESENT_MODE_IMMEDIATE_KHR,VK_PRESENT_MODE_MAILBOX_KHR}) {
            if (std::find(modes.begin(),modes.end(),preferred)!=modes.end()) {create.presentMode=preferred;break;}
        }
    }
    std::cout << "[Vulkan] Present mode: " << (create.presentMode==VK_PRESENT_MODE_IMMEDIATE_KHR?"IMMEDIATE":create.presentMode==VK_PRESENT_MODE_MAILBOX_KHR?"MAILBOX":"FIFO") << '\n';
    create.clipped = VK_TRUE;
    check(vkCreateSwapchainKHR(device_, &create, nullptr, &swapchain_), "vkCreateSwapchainKHR");
    format_ = selected.format;
    images_ = enumerate<VkImage>(
        [this](uint32_t* n, VkImage* images) { return vkGetSwapchainImagesKHR(device_, swapchain_, n, images); },
        "vkGetSwapchainImagesKHR");
    if (images_.empty()) throw std::runtime_error("vkGetSwapchainImagesKHR returned no images");

    VkAttachmentDescription color{};
    color.format = format_;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentDescription depth{};
    depth.format = depthFormat_;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;
    subpass.pDepthStencilAttachment = &depthRef;
    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    const std::array<VkAttachmentDescription, 2> attachments = {color, depth};
    rp.attachmentCount = static_cast<uint32_t>(attachments.size());
    rp.pAttachments = attachments.data();
    rp.subpassCount = 1;
    rp.pSubpasses = &subpass;
    rp.dependencyCount = 1;
    rp.pDependencies = &dependency;
    check(vkCreateRenderPass(device_, &rp, nullptr, &renderPass_), "vkCreateRenderPass");
    // All three passes are compatible: only attachment load/store and layouts differ.
    if (depthSampled_) {
        auto splitAttachments = attachments;
        splitAttachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        splitAttachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        rp.pAttachments = splitAttachments.data();
        if (vkCreateRenderPass(device_, &rp, nullptr, &firstPass_) == VK_SUCCESS) {
            splitAttachments[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            splitAttachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            splitAttachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            splitAttachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            splitAttachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            if(vkCreateRenderPass(device_, &rp, nullptr, &resumePass_) != VK_SUCCESS) {
                vkDestroyRenderPass(device_, firstPass_, nullptr); firstPass_=VK_NULL_HANDLE; resumePass_=VK_NULL_HANDLE;
            }
        } else firstPass_=VK_NULL_HANDLE;
    }
    views_.reserve(images_.size());
    depth_.reserve(images_.size());
    framebuffers_.reserve(images_.size());
    presentReady_.reserve(images_.size());
    if(presentFences_)presentSync_.reserve(images_.size());
    for (VkImage image : images_) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format_;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.baseMipLevel = 0;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.baseArrayLayer = 0;
        view.subresourceRange.layerCount = 1;
        VkImageView out = VK_NULL_HANDLE;
        check(vkCreateImageView(device_, &view, nullptr, &out), "vkCreateImageView");
        views_.push_back(out);
        depth_.push_back(createDepthImage());
        const std::array<VkImageView, 2> attachmentsForImage = {views_.back(), depth_.back().view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = renderPass_;
        fb.attachmentCount = static_cast<uint32_t>(attachmentsForImage.size());
        fb.pAttachments = attachmentsForImage.data();
        fb.width = extent_.width;
        fb.height = extent_.height;
        fb.layers = 1;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        check(vkCreateFramebuffer(device_, &fb, nullptr, &framebuffer), "vkCreateFramebuffer");
        framebuffers_.push_back(framebuffer);
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore ready = VK_NULL_HANDLE;
        check(vkCreateSemaphore(device_, &sem, nullptr, &ready), "vkCreateSemaphore(present)");
        presentReady_.push_back(ready);
        if(presentFences_){
            PresentSync sync;
            VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            check(vkCreateFence(device_,&fence,nullptr,&sync.fence),"vkCreateFence(present)");
            presentSync_.push_back(sync);
        }
    }
    imageInFlight_.assign(images_.size(), VK_NULL_HANDLE);
    recreateRequested_ = false;
    ++swapchainGeneration_;
}

bool VulkanFrameRuntime::resizedOrMinimized() const {
    return requestedFbWidth_ <= 0 || requestedFbHeight_ <= 0 ||
           windowFbWidth_ != requestedFbWidth_ || windowFbHeight_ != requestedFbHeight_;
}

VkResult VulkanFrameRuntime::pollPresentFence(uint32_t imageIndex) const {
    if(!presentFences_)return VK_SUCCESS;
    const auto& sync=presentSync_.at(imageIndex);
    if(!sync.submission.pending())return VK_SUCCESS;
    const auto result=observeResult(vkGetFenceStatus(device_,sync.fence));
    return sync.submission.observe(result,VulkanSubmissionFence::Clock::now());
}

bool VulkanFrameRuntime::swapchainReadyForRecreation() const {
    for(const auto& sync:frames_){
        const auto status=pollFrameFence(sync.completed);
        if(status==VK_NOT_READY)return false;
        check(status,"vkGetFenceStatus(resize)");
    }
    for(uint32_t i=0;i<presentSync_.size();++i){
        const auto status=pollPresentFence(i);
        if(status==VK_NOT_READY)return false;
        check(status,"vkGetFenceStatus(present resize)");
    }
    return true;
}

void VulkanFrameRuntime::recreateSwapchain() {
    if (frameOpen_) throw std::logic_error("Cannot recreate swapchain with active frame");
    if (requestedFbWidth_ <= 0 || requestedFbHeight_ <= 0) return;
    if (!swapchainReadyForRecreation()) return;
    // Frame fences do NOT retire WSI's use of the wait semaphores. Where
    // supported, only the old swapchain's presentation fences were polled.
    // Unextended Vulkan retains the compatibility barrier on the driver lane.
    if (!presentFences_) check(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(resize compatibility)");
    destroySwapchain();
    createSwapchain();
}

bool VulkanFrameRuntime::frameSlotReady() const try {
    requireFrameAvailable();
    if (!device_ || frameOpen_) return false;
    const auto status = pollFrameFence(frames_[frameSlot_].completed);
    if (status == VK_NOT_READY) return false;
    check(status, "vkGetFenceStatus(frame readiness)");
    if (acquiredImage_ != UINT32_MAX) {
        const auto presentation=pollPresentFence(acquiredImage_);
        if(presentation==VK_NOT_READY)return false;
        check(presentation,"vkGetFenceStatus(present readiness)");
        const auto previous = imageInFlight_[acquiredImage_];
        if (previous && previous != frames_[frameSlot_].completed) {
            const auto imageStatus = pollFrameFence(previous);
            if (imageStatus == VK_NOT_READY) return false;
            check(imageStatus, "vkGetFenceStatus(image readiness)");
        }
    }
    return true;
} catch (...) {
    frameFailed_ = true;
    throw;
}
uint32_t VulkanFrameRuntime::completedFrameSlots(const Frame& frame,uint32_t requested)const {
    requireFrameAvailable();
    if(!device_||!frameOpen_||frame.frameSlot!=frameSlot_||frame.frameSlot>=kFramesInFlight)
        throw std::logic_error("completedFrameSlots requires current open frame");
    uint32_t mask=uint32_t(1)<<frame.frameSlot;
    for(uint32_t i=0;i<kFramesInFlight;++i){
        if(!(requested&(uint32_t(1)<<i))||i==frame.frameSlot)continue;
        const auto status=pollFrameFence(frames_[i].completed);
        if(status==VK_SUCCESS)mask|=uint32_t(1)<<i;
        else if(status!=VK_NOT_READY)check(status,"vkGetFenceStatus(mesh readback)");
    }
    return mask;
}
bool VulkanFrameRuntime::beginFrame(Frame& frame) try {
    requireFrameAvailable();
    if (!device_ || frameOpen_) throw std::logic_error("beginFrame invalid state");
    if(memoryBudgetTick_++%30u==0)refreshMemoryBudget();
    frame = {};
    if (acquiredImage_==UINT32_MAX && (resizedOrMinimized() || recreateRequested_ || !swapchain_)) {
        recreateSwapchain();
        return false;
    }
    FrameSync& sync = frames_[frameSlot_];
    const auto slotStatus=pollFrameFence(sync.completed);
    if(slotStatus==VK_NOT_READY)return false;
    check(slotStatus,"vkGetFenceStatus(frame)");
    uint32_t imageIndex=acquiredImage_;
    if(imageIndex==UINT32_MAX){
    const VkResult acquired = vkAcquireNextImageKHR(device_, swapchain_, 0,
                                                      sync.acquired, VK_NULL_HANDLE, &imageIndex);
    if(acquired==VK_NOT_READY || acquired==VK_TIMEOUT)return false;
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        recreateSwapchain();
        return false;
    }
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR)
        check(acquired, "vkAcquireNextImageKHR");
    if (imageIndex >= images_.size()) throw std::runtime_error("Swapchain returned invalid image index");
    if (acquired == VK_SUBOPTIMAL_KHR) recreateRequested_ = true;
    acquiredImage_=imageIndex;
    }
    if (VkFence previous = imageInFlight_[imageIndex]; previous && previous != sync.completed){
        const auto imageStatus=pollFrameFence(previous);
        if(imageStatus==VK_NOT_READY)return false;
        check(imageStatus,"vkGetFenceStatus(image)");
    }
    const auto presentation=pollPresentFence(imageIndex);
    if(presentation==VK_NOT_READY)return false;
    check(presentation,"vkGetFenceStatus(present image)");
    // Always wait before resetting a per-frame pool. No per-draw allocations.
    check(vkResetCommandPool(device_, sync.commandPool, 0), "vkResetCommandPool(frame)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(sync.commandBuffer, &begin), "vkBeginCommandBuffer(frame)");
    frame = {sync.commandBuffer, renderPass_, framebuffers_[imageIndex], extent_, imageIndex, frameSlot_};
    acquiredImage_ = imageIndex;
    frameOpen_ = true;
    postRecorded_ = false;
    colorPassOpen_ = false;
    colorPassRecorded_ = false;
    splitPending_ = false;
    return true;
} catch (...) {
    markFrameFailed();
    throw;
}

void VulkanFrameRuntime::beginColorPass(const Frame& frame, std::array<float, 4> clearColor,
                                        bool recordSecondaryDraws, bool split) {
    requireFrameAvailable();
    if (!frameOpen_ || colorPassOpen_ || colorPassRecorded_ ||
        frame.frameSlot != frameSlot_ || frame.imageIndex != acquiredImage_ ||
        frame.cmd != frames_[frameSlot_].commandBuffer)
        throw std::logic_error("beginColorPass: frame or render-pass state invalid");
    std::array<VkClearValue, 2> clears{};
    std::copy(clearColor.begin(), clearColor.end(), clears[0].color.float32);
    clears[1].depthStencil.depth = 1.0f;
    clears[1].depthStencil.stencil = 0;
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    if(split && !supportsDepthPyramid()) throw std::logic_error("split pass unsupported");
    splitPending_ = split;
    begin.renderPass = split ? firstPass_ : frame.renderPass;
    begin.framebuffer = frame.framebuffer;
    begin.renderArea = {{0, 0}, frame.extent};
    begin.clearValueCount = static_cast<uint32_t>(clears.size());
    begin.pClearValues = clears.data();
    // Secondary draw buffers can be executed in a separate compatible pass.
    vkCmdBeginRenderPass(frame.cmd, &begin, recordSecondaryDraws
        ? VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS : VK_SUBPASS_CONTENTS_INLINE);
    colorPassOpen_ = true;
}

void VulkanFrameRuntime::resumeColorPass(const Frame& frame, bool secondary) {
    requireFrameAvailable();
    if(!frameOpen_ || colorPassOpen_ || !colorPassRecorded_ || !splitPending_ ||
       frame.frameSlot != frameSlot_ || frame.imageIndex != acquiredImage_ ||
       frame.cmd != frames_[frameSlot_].commandBuffer)
        throw std::logic_error("resumeColorPass invalid state");
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass=resumePass_; begin.framebuffer=frame.framebuffer;
    begin.renderArea={{0,0},frame.extent};
    vkCmdBeginRenderPass(frame.cmd,&begin,secondary?VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS:VK_SUBPASS_CONTENTS_INLINE);
    splitPending_=false; colorPassRecorded_=false; colorPassOpen_=true;
}

void VulkanFrameRuntime::endColorPass(const Frame& frame) {
    requireFrameAvailable();
    if (!frameOpen_ || !colorPassOpen_ || frame.frameSlot != frameSlot_ || frame.cmd != frames_[frameSlot_].commandBuffer)
        throw std::logic_error("endColorPass called outside the active frame");
    vkCmdEndRenderPass(frame.cmd);
    colorPassOpen_ = false;
    colorPassRecorded_ = true;
}

void VulkanFrameRuntime::copySceneForPost(const Frame& frame,VkImage sample,bool alreadySampled){
    requireFrameAvailable();
    if(!sceneCopySupported_||!sample||!frameOpen_||colorPassOpen_||!colorPassRecorded_||splitPending_||
       postRecorded_||frame.frameSlot!=frameSlot_||frame.imageIndex!=acquiredImage_||
       frame.cmd!=frames_[frameSlot_].commandBuffer)
        throw std::logic_error("copySceneForPost invalid frame");
    const auto swap=images_.at(frame.imageIndex);
    const auto barrier=[](VkImage image,VkImageLayout oldLayout,VkImageLayout newLayout,
                          VkAccessFlags src,VkAccessFlags dst){
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask=src;b.dstAccessMask=dst;b.oldLayout=oldLayout;b.newLayout=newLayout;
        b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=image;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};return b;
    };
    const std::array before{
        barrier(swap,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT),
        barrier(sample,alreadySampled?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,alreadySampled?VK_ACCESS_SHADER_READ_BIT:0u,VK_ACCESS_TRANSFER_WRITE_BIT)};
    vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,uint32_t(before.size()),before.data());
    VkImageCopy copy{};
    copy.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.dstSubresource=copy.srcSubresource;
    copy.extent={frame.extent.width,frame.extent.height,1};
    vkCmdCopyImage(frame.cmd,swap,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,sample,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    const std::array after{
        barrier(swap,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
        barrier(sample,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT)};
    vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0,0,nullptr,0,nullptr,uint32_t(after.size()),after.data());
    postRecorded_=true;
}
void VulkanFrameRuntime::beginPostColorPass(const Frame& frame){
    if(!postRecorded_||!colorPassRecorded_||colorPassOpen_||splitPending_||
       frame.frameSlot!=frameSlot_||frame.imageIndex!=acquiredImage_)
        throw std::logic_error("beginPostColorPass invalid frame");
    colorPassRecorded_=false;
    // The composite covers the entire target; no swapchain load or preserved depth is needed.
    beginColorPass(frame,{0.f,0.f,0.f,1.f});
}

void VulkanFrameRuntime::endFrame(const Frame& frame) try {
    requireFrameAvailable();
    if (!frameOpen_ || colorPassOpen_ || !colorPassRecorded_ || splitPending_ ||
        frame.frameSlot != frameSlot_ || frame.imageIndex != acquiredImage_ ||
        frame.cmd != frames_[frameSlot_].commandBuffer)
        throw std::logic_error("endFrame requires completed color/depth pass");
    FrameSync& sync = frames_[frameSlot_];
    check(vkEndCommandBuffer(frame.cmd), "vkEndCommandBuffer(frame)");
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const VkSemaphore done = presentReady_[frame.imageIndex];
#if defined(VK_EXT_swapchain_maintenance1)
    VkSwapchainPresentFenceInfoEXT fenceInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT};
    if(presentFences_){
        auto& presentSync=presentSync_[frame.imageIndex];
        check(vkResetFences(device_,1,&presentSync.fence),"vkResetFences(present)");
        fenceInfo.swapchainCount=1;
        fenceInfo.pFences=&presentSync.fence;
    }
#endif
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &sync.acquired;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &frame.cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &done;
    check(vkResetFences(device_, 1, &sync.completed), "vkResetFences(frame)");
    check(vkQueueSubmit(graphicsQueue_, 1, &submit, sync.completed), "vkQueueSubmit(frame)");
    sync.submission.submitted(VulkanSubmissionFence::Clock::now());
    imageInFlight_[frame.imageIndex] = sync.completed;
    // The queue owns this frame, even if presentation fails afterwards.
    // Do not leave it looking like an unsubmitted recording on that path.
    frameOpen_ = false;
    colorPassRecorded_ = false;
    postRecorded_ = false;
    acquiredImage_ = UINT32_MAX;
    frameSlot_ = (frameSlot_ + 1) % kFramesInFlight;
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &done;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &frame.imageIndex;
#if defined(VK_EXT_swapchain_maintenance1)
    if(presentFences_)present.pNext=&fenceInfo;
#endif
    const VkResult result = vkQueuePresentKHR(graphicsQueue_, &present);
    // WSI surface/out-of-date rejection still enqueues the queue operations.
    // A failed submit (OOM, device loss, etc.) must not create a phantom fence.
    if(presentFences_ && (result==VK_SUCCESS || result==VK_SUBOPTIMAL_KHR ||
       result==VK_ERROR_OUT_OF_DATE_KHR || result==VK_ERROR_SURFACE_LOST_KHR))
        presentSync_[frame.imageIndex].submission.submitted(VulkanSubmissionFence::Clock::now());
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
        recreateRequested_ = true;
    else check(result, "vkQueuePresentKHR");
    if(result==VK_SUCCESS || result==VK_SUBOPTIMAL_KHR){
        ++framesPresented_;
        // Present cadence is independent of the gameplay loop cadence.
        try {
            static std::ofstream csv([]{const char* p=std::getenv("OPTICRAFT_FRAME_CSV");return p?std::string(p)+".present.csv":std::string{};}());
            if(csv){
                const auto now=std::chrono::steady_clock::now();
                static auto previous=now;
                if(framesPresented_>1)csv << framesPresented_ << ',' << std::chrono::duration<double,std::milli>(now-previous).count() << '\n';
                previous=now;
            }
        } catch (...) { /* Optional telemetry cannot invalidate a submitted frame. */ }
    }
} catch (...) {
    markFrameFailed();
    throw;
}

void VulkanFrameRuntime::destroySwapchain() noexcept {
    if (!device_) return;
    for (const auto& sync : presentSync_) if(sync.fence)vkDestroyFence(device_,sync.fence,nullptr);
    presentSync_.clear();
    for (auto semaphore : presentReady_) if (semaphore) vkDestroySemaphore(device_, semaphore, nullptr);
    presentReady_.clear();
    for (auto framebuffer : framebuffers_) if (framebuffer) vkDestroyFramebuffer(device_, framebuffer, nullptr);
    framebuffers_.clear();
    for (const auto& depth : depth_) {
        if (depth.view) vkDestroyImageView(device_, depth.view, nullptr);
        if (depth.image) vkDestroyImage(device_, depth.image, nullptr);
        if (depth.memory) freeTrackedMemory(device_,depth.memory);
    }
    depth_.clear();
    if(firstPass_) vkDestroyRenderPass(device_,firstPass_,nullptr);
    if(resumePass_) vkDestroyRenderPass(device_,resumePass_,nullptr);
    firstPass_=resumePass_=VK_NULL_HANDLE;
    if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
    renderPass_ = VK_NULL_HANDLE;
    for (auto view : views_) if (view) vkDestroyImageView(device_, view, nullptr);
    views_.clear();
    images_.clear();
    imageInFlight_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    format_ = VK_FORMAT_UNDEFINED;
    sceneCopySupported_=false;postRecorded_=false;
    extent_ = {};
    windowFbWidth_ = windowFbHeight_ = 0;
}

void VulkanFrameRuntime::waitForIdleForTeardown() noexcept {
    if(!device_)return;
    // Actual Vulkan result, NOT the shared loss latch (F9 can synthesize it).
    // On other failures we cannot prove retirement of pending GPU accesses.
    bool warned=false;
    for(;;){
        const auto result=observeResult(vkDeviceWaitIdle(device_));
        if(result==VK_ERROR_DEVICE_LOST)return; // actual driver result, not the injection latch
        if(VulkanSubmissionFence::retirementProved(result))break;
        if(!warned){
            std::fprintf(stderr,"[Vulkan] device idle failed (VkResult=%d); preserving resources and retrying\n",int(result));
            warned=true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    // Device idle only covers fence-bearing queue work. With WSI fences
    // enabled, their own completion is required before consuming/destroying
    // the swapchain and its binary semaphores.
    for(auto& sync:presentSync_){
        while(sync.submission.pending()){
            const auto result=observeResult(vkWaitForFences(device_,1,&sync.fence,VK_TRUE,
                VulkanSubmissionFence::retireSliceNs));
            if(result==VK_ERROR_DEVICE_LOST)return;
            sync.submission.observe(result,VulkanSubmissionFence::Clock::now());
            if(result!=VK_SUCCESS && result!=VK_TIMEOUT && result!=VK_NOT_READY)
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    }
}

void VulkanFrameRuntime::shutdown() noexcept {
    waitForIdleForTeardown();
    destroyIdle();
}

void VulkanFrameRuntime::destroyIdle() noexcept {
    surfaceMaintenanceExt_=false;surfaceMaintenanceKhr_=false;
    memoryBudgetSupported_=false;memoryBudgetTick_=0;memoryBudgetSample_={};driverHeapBudget_={};driverHeapUsage_={};
    if (device_) {
        destroySwapchain();
        for (auto& f : frames_) {
            if (f.completed) vkDestroyFence(device_, f.completed, nullptr);
            if (f.acquired) vkDestroySemaphore(device_, f.acquired, nullptr);
            if (f.commandPool) vkDestroyCommandPool(device_, f.commandPool, nullptr);
            f = {};
        }
        pipelineCache_.close(!deviceLost());
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (surface_ && instance_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
    if (debugMessenger_ && instance_) {
        auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroyMessenger) destroyMessenger(instance_, debugMessenger_, nullptr);
    }
    debugMessenger_ = VK_NULL_HANDLE;
    if (instance_) vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    physical_ = VK_NULL_HANDLE;
    depthFormat_ = VK_FORMAT_UNDEFINED;
    presentFences_=false;
    depthSampled_=false; splitPending_=false;
    graphicsQueue_ = VK_NULL_HANDLE;
    worldgenQueue_ = VK_NULL_HANDLE;
    graphicsFamily_ = UINT32_MAX;
    window_ = nullptr;
    requestedFbWidth_ = requestedFbHeight_ = 0;
    windowFbWidth_ = windowFbHeight_ = 0;
    frameOpen_ = false;
    frameFailed_ = false;
    colorPassOpen_ = false;
    colorPassRecorded_ = false;
    recreateRequested_ = false;
    frameSlot_ = 0;
    acquiredImage_ = UINT32_MAX;
}

} // namespace OptiCraft::Vulkan
