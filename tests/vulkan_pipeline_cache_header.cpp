#include "rendering/vulkan/core/VulkanPipelineCacheFile.h"
#include <cassert>
#include <iostream>
int main(){
    using C=OptiCraft::Vulkan::VulkanPipelineCacheFile;
    VkPhysicalDeviceProperties p{};p.vendorID=0x1234;p.deviceID=0xabcd;
    for(int i=0;i<VK_UUID_SIZE;++i)p.pipelineCacheUUID[i]=uint8_t(i*7);
    std::vector<uint8_t> b(64);
    auto u32=[&](size_t at,uint32_t v){for(int i=0;i<4;++i)b[at+i]=uint8_t(v>>(i*8));};
    u32(0,32);u32(4,1);u32(8,p.vendorID);u32(12,p.deviceID);
    std::copy_n(p.pipelineCacheUUID,VK_UUID_SIZE,b.begin()+16);
    assert(C::compatible(b,p));assert(!C::compatible(std::span(b).first(31),p));
    for(size_t i:{0,4,8,12,16,31}){b[i]^=1;assert(!C::compatible(b,p));b[i]^=1;}
    assert(C::compatible(b,p));
    std::cout<<"pipeline cache header identity/length/version validation PASS\n";
}
