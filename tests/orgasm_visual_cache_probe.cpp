#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/vulkan/streaming/Vulkan_Chunk_Capture.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "rendering/vulkan/core/VulkanGameMirror.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cstdlib>
#include <chrono>
#include <thread>
#include <iostream>
#include <memory>
int main(){
    using namespace std::chrono_literals;
    using namespace OptiCraft::Vulkan;
    World_File file("worlds/exact-visual-qa/world.json");World_Settings st;
    st.name="Exact visual QA";st.dimension="overworld";st.generation_algorithm=9;st.seed=31337;
    if(!file.save(st))return 2;
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);
    const auto folder=get_dimension_info(Dimension_Id::Overworld).storage_key("Classic");
    Chunk_Block_Grid grid;grid.set(0,0,0,Block_Types::Prismarine_Bricks);
    if(!file.save_chunk(6,4,0,folder,grid)||!file.flush_chunks(folder))return 3;
    Chunk_Manager chunks(12,false,false);
    chunks.set_world_generator(gen);chunks.set_world_storage(file,folder);
    chunks.set_vulkan_primary(true);chunks.set_gpu_generation_cpu_radius(2);chunks.set_vertical_radius(4);
    const auto start=std::chrono::steady_clock::now();
    std::shared_ptr<const PreparedChunk> image;
    auto step=[&](float x,float y,float z){chunks.update_player_position(x,y,z,1.8f);std::this_thread::sleep_for(5ms);};
    while(std::chrono::steady_clock::now()-start<30s){
        step(16,130,16);
        if(chunks.exact_visual_snapshot(6,4,0))return 4;
        if(chunks.exact_visual_count())for(const auto& member:chunks.get_vulkan_resident_chunks()){
            auto p=member.position;auto v=chunks.exact_visual_snapshot(p.x,p.y,p.z);
            if(v&&v->containsBlocks){image=std::move(v);break;}
        }
        if(image){
            const auto* saved=chunks.get_chunk(6,4,0);
            if(saved){if(saved->get_block(0,0,0)!=Block_Types::Prismarine_Bricks)return 11;break;}
        }
    }
    if(!chunks.get_chunk(6,4,0))return 12;
    if(chunks.surface_preview_snapshot())return 13; // coarse proxy is opt-in
    if(!image){std::cerr<<"no exact visual image, cache="<<chunks.exact_visual_count()<<std::endl;return 5;}
    const auto k=image->key;
    if(chunks.is_chunk_loaded(k.x,k.y,k.z)||chunks.get_chunk(k.x,k.y,k.z))return 6;
    Chunk_Block_Grid optionalDisk;
    if(file.load_chunk(k.x,k.y,k.z,folder,optionalDisk))return 16; // visual-only candidate is not cached

    Vulkan_Chunk_Capture capture;capture.set_capacity(4096);
    bool fed=false;
    for(int i=0;i<300&&!fed;++i){
        Vulkan_Chunk_Capture::Request req{};req.dimension=k.dimension;req.chunk_epoch=chunks.vulkan_resident_epoch();req.tick=i;req.feed_revision=i;
        capture.publish(chunks,chunks.get_vulkan_resident_chunks(),{16,130,16},req);
        auto frame=capture.exchange().acquire();
        if(frame&&frame->get_chunk(k.x,k.y,k.z)==image.get())fed=true;
    }
    if(!fed)return 7;
    std::vector<uint32_t> oldBlocks,oldMeta;image->writeUploadBlockWords(oldBlocks);image->writeUploadMetaWords(oldMeta);
    bool uploaded=false;
    std::vector<LiveChunkPacket> exactPackets;
    VulkanGameChunkFeed feed;
    feed.setTrackedBudget(4096);feed.setPriorityCenter({k.x,k.y,k.z});
    feed.setSink([&](std::vector<LiveChunkPacket>&& packets){
        for(auto& packet:packets)if(packet.position==k&&packet.chunkInstance==image->instance){
            const auto same=[](const auto& a,const auto& b,size_t count){
                if(a.size()==b.size())return a==b;
                if(a.size()==1&&b.size()==count)return std::all_of(b.begin(),b.end(),[&](auto x){return x==a.front();});
                if(b.size()==1&&a.size()==count)return std::all_of(a.begin(),a.end(),[&](auto x){return x==b.front();});
                return false;
            };
            uploaded=same(packet.blockWords,oldBlocks,16384)&&same(packet.metaWords,oldMeta,8192);
            if(uploaded)exactPackets.push_back(std::move(packet));
        }
    });
    for(int i=0;i<20&&!uploaded;++i)feed.acceptPreparedFrame(*capture.exchange().acquire(),k.dimension,16);
    if(!uploaded)return 10;
    const float px=float(k.x)*32+16,py=float(k.y)*32+16,pz=float(k.z)*32+16;
    if(std::getenv("OPTICRAFT_QA_RENDER_EXACT")){
        if(!glfwInit())return 20;
        glfwWindowHint(GLFW_CLIENT_API,GLFW_NO_API);
        auto* window=glfwCreateWindow(640,480,"OptiCraft default exact QA",nullptr,nullptr);
        if(!window)return 21;
        auto& atlases=Atlas_Registry::get_instance();
        if(atlases.load_all("assets/atlases",false)==0)return 22;
        VulkanGameMirror mirror;mirror.initialize(window,Block_Registry::get_instance());
        const glm::vec3 eye(px+60,py+60,pz+60),target(px,py,pz);
        const auto vp=glm::perspective(glm::radians(60.f),640.f/480.f,.1f,280.f)*glm::lookAt(eye,target,glm::vec3(0,1,0));
        mirror.uploadSink()(std::move(exactPackets));
        for(int i=0;i<12;++i){
            glfwPollEvents();mirror.beginGameFrame();mirror.setWorld(vp,{.3f,.55f,.8f},eye,1.f,280.f,glm::normalize(glm::vec3(1,1,1)),{1,1,1,0});
            mirror.present(640,480,false);std::this_thread::sleep_for(10ms);
        }
        std::cout<<"EXACT_VK_DEFAULT frames="<<mirror.framesPresented()<<" key="<<k.x<<","<<k.y<<","<<k.z<<std::endl;
        if(!mirror.framesPresented())return 23;
        mirror.shutdown();glfwDestroyWindow(window);glfwTerminate();
    }
    for(int i=0;i<1600&&!chunks.is_chunk_loaded(k.x,k.y,k.z);++i)step(px,py,pz);
    const auto* full=chunks.get_chunk(k.x,k.y,k.z);
    if(!full||chunks.exact_visual_snapshot(k.x,k.y,k.z))return 8;
    std::array<uint16_t,32768> flat{};full->get_blocks().unpack(flat.data());
    std::vector<uint32_t> blocks(16384);packBlockIds(flat,blocks);
    auto meta=packChunkMetadataWords(full->get_blocks().packed_meta_entries());
    if(oldBlocks.size()==1)oldBlocks.resize(16384,oldBlocks.front());
    if(oldMeta.size()==1)oldMeta.resize(8192,oldMeta.front());
    if(meta.size()==1)meta.resize(8192,meta.front());
    if(blocks!=oldBlocks||meta!=oldMeta)return 9;
    chunks.set_vulkan_primary(false);
    if(chunks.exact_visual_count()||chunks.surface_preview_snapshot())return 14;
    if(!chunks.get_chunk(k.x,k.y,k.z))return 15;
    Chunk_Block_Grid savedAgain;
    if(!file.load_chunk(6,4,0,folder,savedAgain)||savedAgain.get(0,0,0)!=Block_Types::Prismarine_Bricks)return 17;
    std::cout<<"EXACT_VISUAL_ENGINE immutable capture + exact Vulkan upload packet and authoritative promotion by regeneration exact block/meta, saved excluded PASS key "<<k.x<<","<<k.y<<","<<k.z<<std::endl;
}
