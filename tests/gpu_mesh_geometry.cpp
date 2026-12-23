#include "rendering/vulkan/meshing/VulkanGpuMesher.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include <fstream>
#include <iostream>
#include <set>
#include <random>
#include <cstdlib>
using namespace OptiCraft::Vulkan;
void ok(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan failure "+std::to_string(r));}
std::vector<uint32_t> spv(std::string p){std::ifstream f(p,std::ios::binary|std::ios::ate);if(!f)throw std::runtime_error(p);std::vector<uint32_t> v(size_t(f.tellg())/4);f.seekg(0);f.read((char*)v.data(),v.size()*4);return v;}
int main(int argc,char**argv){
 if(argc<2)return 2;
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
 VkInstance instance;ok(vkCreateInstance(&ic,nullptr,&instance));
 uint32_t np=0;ok(vkEnumeratePhysicalDevices(instance,&np,nullptr));std::vector<VkPhysicalDevice> ps(np);ok(vkEnumeratePhysicalDevices(instance,&np,ps.data()));
 for(auto physical:ps){VkPhysicalDeviceProperties prop;vkGetPhysicalDeviceProperties(physical,&prop);if(argc>2 && std::string(prop.deviceName).find(argv[2])==std::string::npos)continue;std::cout<<prop.deviceName<<std::endl;
 uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(physical,&nq,nullptr);std::vector<VkQueueFamilyProperties> families(nq);vkGetPhysicalDeviceQueueFamilyProperties(physical,&nq,families.data());uint32_t family=0;while(!(families[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;
 float priority=1;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
 VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;VkDevice device;ok(vkCreateDevice(physical,&dc,nullptr,&device));VkQueue queue;vkGetDeviceQueue(device,family,0,&queue);
 VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;VkCommandPool pool;ok(vkCreateCommandPool(device,&pc,nullptr,&pool));VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd;ok(vkAllocateCommandBuffers(device,&ca,&cmd));
 {
 std::array<VulkanDeviceBuffer,11> b;GpuMesherBuffers inputs;inputs.byteSizes={131072,128,4,1572864,262144,32,4,16,65536,65536,49156};
 for(size_t i=0;i<b.size();++i){b[i].create(physical,device,inputs.byteSizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);inputs.buffers[i]=b[i].buffer();std::vector<char> zeros(inputs.byteSizes[i]);b[i].write(0,zeros.data(),zeros.size());}
 std::vector<uint32_t> flags(65536);flags[1]=flags[2]=flags[65535]=3;flags[3]=1;flags[4]=2;b[4].write(0,flags.data(),flags.size()*4);
 GpuChunkSlot slot;slot.source[2]=196608;b[1].write(0,&slot,sizeof(slot));
 auto submit=[&](auto record){ok(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&bi));record();VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);ok(vkEndCommandBuffer(cmd));VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;ok(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));ok(vkQueueWaitIdle(queue));};
 std::string dir=argv[1];std::mt19937 rng(132);
 for(unsigned mode=0;mode<3;++mode) for(bool ballot:{false,true}){
 const uint32_t cache=mode?4096u:0u;
 inputs.cacheRectsPerJob=cache;
 inputs.coarseCache=true;
 inputs.bitRows=std::getenv("OPTICRAFT_VULKAN_BIT_ROWS")!=nullptr;
 VkPhysicalDeviceSubgroupProperties sub{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};VkPhysicalDeviceProperties2 pp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};pp.pNext=&sub;vkGetPhysicalDeviceProperties2(physical,&pp);if(ballot && !(sub.supportedOperations&VK_SUBGROUP_FEATURE_BALLOT_BIT))continue;
 VulkanGpuMesher mesher;mesher.initialize(physical,device,inputs,spv(dir+(ballot?"/voxel_count_ballot.comp.spv":"/voxel_count.comp.spv")),spv(dir+(ballot?"/voxel_emit_ballot.comp.spv":"/voxel_emit.comp.spv")),spv(dir+"/voxel_finalize.comp.spv"),spv(dir+"/voxel_publish.comp.spv"));
 for(int test=0;test<17;++test){
 rng.seed(132+test);std::vector<uint16_t> cells(32768);for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){auto&i=cells[y*1024+z*32+x];if(test>=15)i=uint16_t(rng()%5);else if(test==0||test>=12)i=1;else if(test==1)i=(x+y+z)%2?1:0;else if(test==2)i=(x%4==0&&y%4==0&&z%4==0)?2:0;else if(test==3)i=y<12+(x+z)/3?1:0;else i=rng()%5==0?uint16_t(rng()%3==0?65535:1+rng()%2):0;}
 std::vector<uint32_t> words(16384);for(size_t i=0;i<words.size();++i)words[i]=cells[2*i]|uint32_t(cells[2*i+1])<<16;b[0].write(0,words.data(),65536);
 std::vector<uint32_t> neighbor(16384,0x00010001u);b[0].write(65536,neighbor.data(),65536);
 slot.neighborA={-1,-1,-1,-1};slot.neighborB={-1,-1,-1,-1};slot.origin[3]=test==14?13:0;
 if(test==12){slot.neighborA={16384,16384,16384,16384};slot.neighborB[0]=slot.neighborB[1]=16384;}
 if(test==13)slot.neighborA[1]=16384;
 b[1].write(0,&slot,sizeof(slot));
 std::vector<uint8_t> metadata(32768),light(32768);
 if((test>=6 && test<12)||test==16)for(size_t i=0;i<metadata.size();++i){metadata[i]=rng()%4;light[i]=rng()%256;}
 b[8].write(0,metadata.data(),metadata.size());b[9].write(0,light.data(),light.size());
 auto lighting=[&](int x,int y,int z,int f){
     int a=x+int(f==1)-int(f==0),c=y+int(f==3)-int(f==2),d=z+int(f==5)-int(f==4);
     if(a<0||a>=32||c<0||c>=32||d<0||d>=32)return uint32_t(light[y*1024+z*32+x]);
     return uint32_t(light[c*1024+d*32+a]);
 };
 submit([&]{const uint8_t kind=test==14?5:1;mesher.recordCount(cmd,1,{&kind,1});});uint32_t count;b[2].read(0,&count,4);slot.source[2]=count;b[1].write(0,&slot,sizeof(slot));submit([&]{if(mode==2 && count<=cache)mesher.recordFastOpaque(cmd,1,{0,uint64_t(cache)*8});else {const uint8_t kind=cache && count<=cache?129:(test==14?5:1);mesher.recordEmit(cmd,1,{&kind,1});}});uint32_t emitted;b[2].read(0,&emitted,4);if(emitted!=count)throw std::runtime_error("Count/Emit");
 std::vector<std::array<uint32_t,2>> quads(count);if(count)b[3].read(0,quads.data(),count*8);
 using Face=std::array<uint32_t,7>;std::set<Face> expected,actual;
 int dx[]={-1,1,0,0,0,0},dy[]={0,0,-1,1,0,0},dz[]={0,0,0,0,-1,1};
 for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){uint32_t id=cells[y*1024+z*32+x];if(!(flags[id]&1u))continue;for(int f=0;f<6;++f){int a=x+dx[f],c=y+dy[f],d=z+dz[f];if((test==12 && (a<0||a>=32||c<0||c>=32||d<0||d>=32)) || (test==13 && a>=32))continue;if(a<0||a>=32||c<0||c>=32||d<0||d>=32||!(flags[cells[c*1024+d*32+a]]&2u))expected.insert({uint32_t(x),uint32_t(y),uint32_t(z),uint32_t(f),id,metadata[y*1024+z*32+x],lighting(x,y,z,f)});}}
 for(auto q:quads){uint32_t x=q[0]&31,y=q[0]>>5&31,z=q[0]>>10&31,f=q[0]>>15&7,id=(q[0]>>18)|((q[1]&3)<<14),w=1+(q[1]>>18&31),h=1+(q[1]>>23&31);if(f>=6)throw std::runtime_error("face orientation");for(uint32_t r=0;r<h;++r)for(uint32_t c=0;c<w;++c){Face face={x+(f<2?0:c),y+(f<2||f>=4?r:0),z+(f<2?c:f<4?r:0),f,id,metadata[y*1024+z*32+x],lighting(x,y,z,f)};if(!actual.insert(face).second)throw std::runtime_error("overlap");}}
 if(expected!=actual){for(auto q:quads)std::cerr<<std::hex<<q[0]<<" "<<q[1]<<std::dec<<"\n";}
 if(expected!=actual)throw std::runtime_error("Geometry mismatch test="+std::to_string(test)+" ballot="+std::to_string(ballot)+" expected="+std::to_string(expected.size())+" actual="+std::to_string(actual.size()));
 std::cout<<"PASS geometry "<<test<<" ballot="<<ballot<<" mode="<<mode<<" cache="<<cache<<" quads="<<count<<std::endl;
 }
 }
 }
 vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);
 }
 vkDestroyInstance(instance,nullptr);
}
