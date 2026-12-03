#include "rendering/vulkan/ui/VulkanMinimap.h"
#include "utils/configs/Config_World.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace OptiCraft::Vulkan;
static void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan error "+std::to_string(r));}
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 std::ifstream file(argv[1],std::ios::binary|std::ios::ate);require(bool(file),"Missing minimap shader");auto bytes=file.tellg();std::vector<uint32_t> shader(size_t(bytes)/4);file.seekg(0);file.read(reinterpret_cast<char*>(shader.data()),bytes);
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstance instance{};VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;check(vkCreateInstance(&ci,nullptr,&instance));
 uint32_t n=0;check(vkEnumeratePhysicalDevices(instance,&n,nullptr));if(!n)return 77;std::vector<VkPhysicalDevice> devices(n);check(vkEnumeratePhysicalDevices(instance,&n,devices.data()));auto gpu=devices[0];
 uint32_t families=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,nullptr);std::vector<VkQueueFamilyProperties> props(families);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,props.data());
 uint32_t family=0;while(family<families&&!(props[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))++family;if(family==families)return 77;
 float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
 VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;VkDevice device{};check(vkCreateDevice(gpu,&di,nullptr,&device));VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
 {
  VulkanChunkStreamGpu stream;stream.initialize(gpu,device,{8,4,16,true,true,{4,4,4}});
  VulkanMinimap map;std::array<uint32_t,2048> mask{};mask[0]=(1u<<1)|(1u<<7);map.initialize(gpu,device,shader,mask);
  VkCommandPool pool{};VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;pi.queueFamilyIndex=family;check(vkCreateCommandPool(device,&pi,nullptr,&pool));
  VkCommandBuffer cmd{};VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ai,&cmd));
  VkFence fence{};VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fi,nullptr,&fence));
  auto step=[&](uint32_t frame){check(vkResetFences(device,1,&fence));check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));stream.record(cmd,frame);map.record(stream,cmd,frame);check(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&submit,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));};
  auto put=[&](int y,uint64_t id,bool high){
    auto source=std::make_shared<OverlaySnapshot>();source->device=device;source->ticket=id;source->ready=true;source->buffer.create(gpu,device,98304,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    std::vector<uint16_t> blocks(32768,0);for(int z=0;z<32;++z)for(int x=0;x<32;++x){int height=(x/4+z/4)%16;if(!high||((x/4+z/4)&1)==0){blocks[(height*32+z)*32+x]=high?7:1;blocks[((height+1)*32+z)*32+x]=3;}}
    std::vector<uint32_t> words(24576,0);packBlockIds(blocks,std::span<uint32_t>(words.data(),16384));source->buffer.write(0,words.data(),words.size()*4);
    LiveChunkPacket p;p.position={0,-2,y,3};p.chunkInstance=id;p.blocksVersion=1;p.lightWords={0};p.overlayReference={source,id};auto token=stream.submitOwnedGpuSnapshot(std::move(p));require(bool(token),"GPU owner rejected");return *token;
  };
  auto low=put(-1,1,false);auto high=put(0,2,true);step(0);
  std::array<uint32_t,64> tile{};require(!map.tile(stream,0,-2,3,tile),"Read before completion");step(1);step(0);step(1);require(map.tile(stream,0,-2,3,tile),"Missing GPU tile");
  for(int z=0;z<8;++z)for(int x=0;x<8;++x){int h=(x+z)%16;bool top=((x+z)&1)==0;int y=(top?0:-32)+h;uint32_t expected=(uint32_t(y-Config::world_min_y+1)<<16)|(top?7u:1u);require(tile[z*8+x]==expected,"GPU summary differs from CPU reference");}
  // Layer at y=5: wall only at the selected plane, floor below, and no sample above it.
  require(!map.caveTile(stream,0,-2,3,5,tile),"Cave read before completion");step(0);step(1);step(0);step(1);require(map.caveTile(stream,0,-2,3,5,tile),"Missing cave summary");
  for(int z=0;z<8;++z)for(int x=0;x<8;++x){int h=(x+z)%16;bool top=((x+z)&1)==0;uint32_t expected=top&&h<5?(uint32_t(h-Config::world_min_y+1)<<16)|7u:top&&h==5?0xffffffffu:0u;require(tile[z*8+x]==expected,"Cave plane mismatch");}
  require(!map.caveTile(stream,1,-2,3,5,tile),"Cave dimension leak");
  require(stream.discardOwnedChunk(high),"Cannot retire upper source");step(0);require(map.tile(stream,0,-2,3,tile),"Lower tile disappeared");for(auto v:tile)require((v&65535u)==1u,"Retired source leaked into map");
  require(!map.tile(stream,1,-2,3,tile),"Other dimension leaked into map");map.resetIdle();require(!map.tile(stream,0,-2,3,tile),"Reset did not clear summaries");
  step(1);step(0);step(1);require(map.tile(stream,0,-2,3,tile),"Cannot resample after reset");
  vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);map.shutdown();stream.shutdown();
 }
 vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);std::cout<<"Vulkan minimap: 64 cells, negative sections, visibility mask, slot retirement, dimension isolation, reset PASS\n";
}
