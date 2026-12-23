#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <fstream>
#include <string>
#include <cstdlib>
#include <thread>
using namespace std::chrono_literals;
std::atomic<bool> hold_flush=false,entered=false,holding=false;
std::thread::id owner;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    if(std::this_thread::get_id()!=owner&&hold_flush){
        entered=true;holding=true;
        auto end=std::chrono::steady_clock::now()+12s;
        while(hold_flush&&std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(1ms);
        holding=false;
    }
    return __real_fsync(fd);
}
int main(){
    owner=std::this_thread::get_id();
    World_File file("worlds/early-save-probe/world.json");
    World_Settings settings;settings.name="Early Save QA";settings.dimension="flat_test";settings.generation_algorithm=9;
    if(!file.save(settings))return 1;
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Flat_Test);gen->set_generation_algorithm(9);
    const auto folder=get_dimension_info(Dimension_Id::Flat_Test).storage_key("Classic");
    Chunk_Manager chunks(2,false,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,folder);
    chunks.set_vulkan_primary(true);chunks.set_gpu_generation_cpu_radius(2);chunks.set_vertical_radius(2);
    auto step=[&]{chunks.update_player_position(16,2,16,1.8f);std::this_thread::sleep_for(10ms);};
    for(int i=0;i<200;++i)step();
    auto* c=chunks.get_chunk(0,0,0);
    if(!c||!chunks.save_all())return 2;
    entered=false;hold_flush=true;
    if(!chunks.set_block_world(4,2,4,Block_Types::Prismarine_Bricks)){hold_flush=false;return 3;}
    const auto first=c->work_snapshot_epoch();
    const char* trace=std::getenv("OPTICRAFT_QA_TRACE_FILE");
    if(!trace)trace="engine.log";
    auto seen=[&](const std::string& token){
        std::ifstream in(trace);std::string line;
        while(std::getline(in,line))if(line.find(token)!=std::string::npos)return true;
        return false;
    };
    const std::string offer="org_work_snapshot_offer 0 0 0 "+std::to_string(first)+" ";
    for(int i=0;i<800&&(!entered||!seen(offer));++i)step();
    if(!entered||!holding||!seen(offer)){hold_flush=false;return 4;}

    c->set_block(4,2,4,Block_Types::Stone);
    if(c->get_block(4,2,4)!=Block_Types::Stone){hold_flush=false;return 5;}
    c->mark_modified();
    const auto second=c->work_snapshot_epoch();
    if(first==second||!c->needs_work_snapshot()){hold_flush=false;return 6;}
    hold_flush=false;
    for(int i=0;i<800&&c->needs_work_snapshot();++i)step();
    if(c->needs_work_snapshot()||!c->is_modified()||c->get_block(4,2,4)!=Block_Types::Stone)return 7;
    if(!seen("org_work_snapshot_ack 0 0 0 1 0 ")||!seen("org_work_snapshot_ack 0 0 0 1 1 "))return 10;
    Chunk_Block_Grid restored;
    if(!file.load_chunk(0,0,0,folder,restored)||restored.get(4,2,4)!=Block_Types::Stone)return 8;
    // Repeated direct edits do not trigger the fallback scan until the
    // epoch has remained quiet. Existing ordinary live writes are unchanged.
    const auto offers=[&]{
        size_t n=0;std::ifstream in(trace);std::string line;
        while(std::getline(in,line))if(line.find("org_work_snapshot_offer 0 0 0 ")!=std::string::npos)++n;
        return n;
    };
    const auto before=offers();
    for(int i=0;i<12;++i){
        c->set_block(4,2,4,i%2?Block_Types::Stone:Block_Types::Prismarine_Bricks);
        c->mark_modified();
        for(int j=0;j<5;++j)step();
    }
    if(offers()!=before||!c->needs_work_snapshot())return 11;
    for(int i=0;i<800&&c->needs_work_snapshot();++i)step();
    if(c->needs_work_snapshot()||offers()!=before+1)return 12;
    if(!chunks.set_block_world(5,2,4,Block_Types::Dirt)||!chunks.save_all())return 9;
    if(!file.load_chunk(0,0,0,folder,restored)||restored.get(5,2,4)!=Block_Types::Dirt)return 13;
    std::cout<<"EARLY_SAVE_ENGINE quiet 12 edits coalesced to one fallback; manual barrier exact; stale epoch "<<first<<" cannot clear newer "<<second<<
        "; latest Stone durable before manual save, authored provenance retained PASS\n";
}
