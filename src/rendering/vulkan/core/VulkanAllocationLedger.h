#pragma once
#include "rendering/vulkan/core/DeviceMemoryUsage.h"
#include <vulkan/vulkan.h>
#include <map>
#include <mutex>

namespace OptiCraft::Vulkan {
// All explicit device memory allocations, including retired/in-flight buffers.
// Allocation handles are scoped to their logical device. No work on draw hot paths.
class VulkanAllocationLedger {
    struct Record {uint32_t heap;uint64_t bytes;};
    struct Device {std::map<VkDeviceMemory,Record> live;DeviceMemoryUsage usage;};
    std::mutex mutex_;
    std::map<VkDevice,Device> devices_;
public:
    static VulkanAllocationLedger& instance(){static VulkanAllocationLedger ledger;return ledger;}
    VkResult allocate(VkPhysicalDevice physical,VkDevice device,const VkMemoryAllocateInfo& info,VkDeviceMemory& memory,const DeviceMemoryUsage* optionalBudget=nullptr,bool reclaim=false){
        VkPhysicalDeviceMemoryProperties props{};vkGetPhysicalDeviceMemoryProperties(physical,&props);
        if(info.memoryTypeIndex>=props.memoryTypeCount||props.memoryTypes[info.memoryTypeIndex].heapIndex>=props.memoryHeapCount||
           props.memoryTypes[info.memoryTypeIndex].heapIndex>=16)return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        const auto heap=props.memoryTypes[info.memoryTypeIndex].heapIndex;
        const Record reservation{heap,info.allocationSize};
        // Charge the entire allocation before entering the driver. Concurrent
        // allocators and admission snapshots see reservations and retiring
        // allocations, not just handles already returned by the driver.
        try {
            std::lock_guard lock(mutex_);
            auto& d=devices_[device];
            d.usage.count=std::min<uint32_t>(props.memoryHeapCount,16);
            for(uint32_t i=0;i<d.usage.count;++i){
                d.usage.heaps[i].budget=props.memoryHeaps[i].size;
                d.usage.heaps[i].local=(props.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)!=0;
            }
            auto& h=d.usage.heaps[heap];
            if(h.tracked>h.budget || reservation.bytes>h.budget-h.tracked || d.usage.allocations==UINT32_MAX ||
               (optionalBudget && !permitsOptionalHeapGrowth(*optionalBudget,heap,h.tracked,reservation.bytes,reclaim))){
                if(!d.usage.allocations)devices_.erase(device);
                return VK_ERROR_OUT_OF_DEVICE_MEMORY;
            }
            h.tracked+=reservation.bytes;h.used=h.tracked;++d.usage.allocations;
        } catch(...) {return VK_ERROR_OUT_OF_HOST_MEMORY;}
        VkDeviceMemory allocated=VK_NULL_HANDLE;
        const auto result=vkAllocateMemory(device,&info,nullptr,&allocated);
        if(result!=VK_SUCCESS){debit(device,reservation);return result;}
        try {
            std::lock_guard lock(mutex_);
            devices_.at(device).live.emplace(allocated,reservation);
        } catch(...) {
            // The reservation stays charged until the driver returns from free.
            vkFreeMemory(device,allocated,nullptr);
            debit(device,reservation);return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        memory=allocated;return VK_SUCCESS;
    }
    void free(VkDevice device,VkDeviceMemory memory) noexcept {
        if(!memory)return;
        Record retiring{};bool tracked=false;
        {
            std::lock_guard lock(mutex_);
            auto d=devices_.find(device);
            if(d!=devices_.end()){
                auto i=d->second.live.find(memory);
                if(i!=d->second.live.end()){
                    retiring=i->second;tracked=true;
                    // Remove the handle before the driver can reuse it, but keep
                    // its bytes charged until the actual free returns.
                    d->second.live.erase(i);
                }
            }
        }
        // Every explicit allocation in this engine is admitted by this ledger.
        // Unknown handles (including a concurrent second retirement) must not
        // reach vkFreeMemory. A stale handle reused by a new allocation still
        // requires correct lifetime ownership at its caller.
        if(!tracked)return;
        // Never hold the global ledger lock across a potentially stalled driver.
        vkFreeMemory(device,memory,nullptr);
        debit(device,retiring);
    }
private:
    void debit(VkDevice device,Record record) noexcept {
        std::lock_guard lock(mutex_);
        auto d=devices_.find(device);
        if(d==devices_.end())return;
        auto& h=d->second.usage.heaps[record.heap];
        h.tracked-=record.bytes;h.used=h.tracked;
        if(--d->second.usage.allocations==0)devices_.erase(d);
    }
public:
    DeviceMemoryUsage snapshot(VkDevice device){
        std::lock_guard lock(mutex_);auto it=devices_.find(device);
        return it==devices_.end()?DeviceMemoryUsage{}:it->second.usage;
    }
};
inline VkResult allocateTrackedMemory(VkPhysicalDevice p,VkDevice d,const VkMemoryAllocateInfo& i,VkDeviceMemory& m,const DeviceMemoryUsage* optionalBudget=nullptr,bool reclaim=false){return VulkanAllocationLedger::instance().allocate(p,d,i,m,optionalBudget,reclaim);}
inline void freeTrackedMemory(VkDevice d,VkDeviceMemory m)noexcept{VulkanAllocationLedger::instance().free(d,m);}
inline DeviceMemoryUsage trackedMemory(VkDevice d){return VulkanAllocationLedger::instance().snapshot(d);}
}
