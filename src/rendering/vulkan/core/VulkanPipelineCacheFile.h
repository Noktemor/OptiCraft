#pragma once
#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace OptiCraft::Vulkan {
// Disposable driver compilation data, never a world/save authority.
// Spec cache header v1 is exactly 32 bytes with little-endian fields.
class VulkanPipelineCacheFile {
public:
    static constexpr size_t maxBytes=64u*1024u*1024u;
    static bool compatible(std::span<const uint8_t> bytes,const VkPhysicalDeviceProperties& p)noexcept{
        if(bytes.size()<32||bytes.size()>maxBytes)return false;
        const auto u32=[&](size_t i){return uint32_t(bytes[i])|(uint32_t(bytes[i+1])<<8)|
            (uint32_t(bytes[i+2])<<16)|(uint32_t(bytes[i+3])<<24);};
        return u32(0)==32&&u32(4)==VK_PIPELINE_CACHE_HEADER_VERSION_ONE&&
            u32(8)==p.vendorID&&u32(12)==p.deviceID&&
            std::equal(bytes.begin()+16,bytes.begin()+32,p.pipelineCacheUUID);
    }
    VulkanPipelineCacheFile()=default;
    VulkanPipelineCacheFile(const VulkanPipelineCacheFile&)=delete;
    VulkanPipelineCacheFile& operator=(const VulkanPipelineCacheFile&)=delete;
    void open(VkPhysicalDevice physical,VkDevice device)noexcept{
        const char* flag=std::getenv("OPTICRAFT_VULKAN_PIPELINE_CACHE");
        if(!device||cache_||(flag&&flag[0]=='0'))return;
        device_=device;
        vkGetPhysicalDeviceProperties(physical,&properties_);
        std::vector<uint8_t> bytes;
        try{
            static constexpr char hex[]="0123456789abcdef";
            std::string name;
            for(auto v:properties_.pipelineCacheUUID){name+=hex[v>>4];name+=hex[v&15];}
            name+='-';name+=std::to_string(properties_.vendorID);name+='-';name+=std::to_string(properties_.deviceID);
            name+='-';name+=std::to_string(properties_.driverVersion);name+=".bin";
            path_=std::filesystem::path(".opticraft_cache")/"vulkan"/name;
            std::error_code ec;const auto size=std::filesystem::file_size(path_,ec);
            if(!ec&&size>=32&&size<=maxBytes){
                bytes.resize(size_t(size));std::ifstream in(path_,std::ios::binary);
                if(!in.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()))||!compatible(bytes,properties_))bytes.clear();
            }
        }catch(...){bytes.clear();path_.clear();}
        VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        ci.initialDataSize=bytes.size();ci.pInitialData=bytes.empty()?nullptr:bytes.data();
        if(vkCreatePipelineCache(device_,&ci,nullptr,&cache_)!=VK_SUCCESS){
            cache_=VK_NULL_HANDLE;ci.initialDataSize=0;ci.pInitialData=nullptr;bytes.clear();
            if(vkCreatePipelineCache(device_,&ci,nullptr,&cache_)!=VK_SUCCESS)cache_=VK_NULL_HANDLE;
        }
        try{if(cache_)std::cout<<"[Vulkan] pipeline cache loaded "<<bytes.size()<<" bytes\n";}catch(...){}
    }
    VkPipelineCache get()const noexcept{return cache_;}
    void close(bool save)noexcept{
        if(!cache_)return;
        if(save&&!path_.empty())try{
            size_t size=0;
            if(vkGetPipelineCacheData(device_,cache_,&size,nullptr)==VK_SUCCESS&&size>=32&&size<=maxBytes){
                std::vector<uint8_t> bytes(size);
                const auto status=vkGetPipelineCacheData(device_,cache_,&size,bytes.data());
                if(status==VK_SUCCESS&&size<=bytes.size()){
                    bytes.resize(size);
                    if(compatible(bytes,properties_)){
                        std::error_code ec;std::filesystem::create_directories(path_.parent_path(),ec);
                        if(!ec){
                            auto tmp=path_;tmp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
                            std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
                            out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
                            out.close();
                            if(out)std::filesystem::rename(tmp,path_,ec);
                            if(!out||ec){std::error_code ignore;std::filesystem::remove(tmp,ignore);}
                            else std::cout<<"[Vulkan] pipeline cache stored "<<bytes.size()<<" bytes\n";
                        }
                    }
                }
            }
        }catch(...){}
        vkDestroyPipelineCache(device_,cache_,nullptr);cache_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;
    }
private:
    VkDevice device_=VK_NULL_HANDLE;VkPipelineCache cache_=VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties_{};std::filesystem::path path_;
};
}
