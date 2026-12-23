#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>
#include <algorithm>
#include <iostream>
using namespace std::chrono_literals;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
int main(){
    const fs::path root="worlds/orgasm-release-guard";
    fs::create_directories(root);
    World_Settings st;st.name="Release Guard";st.dimension="flat_test";st.generation_algorithm=9;st.seed=31337;
    if(!World_File(root/"world.json").save(st))return 1;
    const auto folder=get_dimension_info(Dimension_Id::Flat_Test).storage_key("Classic");
    World_Checkpoint checkpoint;if(!checkpoint.open(root))return 2;
    const auto work=checkpoint.working();
    uint8_t beforeLight=0;double durableMs=0;std::vector<double> owner;
    const auto configure=[&](Chunk_Manager& c,const World_File& f){
        auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Flat_Test);
        g->set_generation_algorithm(9);
        c.set_world_generator(g);c.set_world_storage(f,folder);
        c.set_vulkan_primary(true);c.set_gpu_generation_cpu_radius(2);c.set_vertical_radius(2);
    };
    {
        World_File file(work/"world.json");Chunk_Manager world(2,false,false);configure(world,file);
        auto step=[&](float x,float z){const auto t=Clock::now();world.update_player_position(x,2,z,1.8f);
            owner.push_back(std::chrono::duration<double,std::milli>(Clock::now()-t).count());std::this_thread::sleep_for(2ms);};
        for(int i=0;i<1200&&!world.get_chunk(0,0,0);++i)step(16,16);
        if(!world.get_chunk(0,0,0))return 3;
        if(!world.set_block_world(4,2,4,Block_Types::Chest))return 4;
        auto* chest=world.get_block_entity(4,2,4);
        if(!chest||chest->slots.size()<1)return 5;
        chest->slots[0].type=Block_Types::Cobblestone;chest->slots[0].count=7;chest->slots[0].custom_name="ORGASM-proof";
        if(!world.set_block_world(5,2,4,Block_Types::Glowstone))return 6;
        for(int i=0;i<33;++i){
            if(!world.set_block_world(8,2,4,i%2?Block_Types::Stone:Block_Types::Prismarine_Bricks))return 7;
            step(16,16);
        }
        for(int i=0;i<1000;++i){
            auto* c=world.get_chunk(0,0,0);if(!c)return 8;
            beforeLight=c->get_light_grid().get_block(5,2,5);
            if(beforeLight>=13&&!c->needs_work_snapshot())break;
            step(16,16);
        }
        if(beforeLight<13)return 9;
        for(int i=0;i<1400&&world.get_chunk(0,0,0);++i)step(640,640);
        if(world.get_chunk(0,0,0))return 10;
        const auto started=Clock::now();
        if(!world.save_all()||!file.checkpoint([&]{return checkpoint.commit();}))return 11;
        durableMs=std::chrono::duration<double,std::milli>(Clock::now()-started).count();
        Chunk_Block_Grid saved;
        if(!file.load_chunk(0,0,0,folder,saved)||saved.get(8,2,4)!=Block_Types::Prismarine_Bricks)return 12;
    }
    Region_File::forget_under(work);checkpoint.close();
    World_Checkpoint reopened;if(!reopened.open(root))return 13;
    uint8_t afterLight=0;
    {
        World_File file(reopened.working()/"world.json");Chunk_Manager world(2,false,false);configure(world,file);
        for(int i=0;i<1600;++i){
            world.update_player_position(16,2,16,1.8f);
            if(auto* c=world.get_chunk(0,0,0)){
                afterLight=c->get_light_grid().get_block(5,2,5);
                if(afterLight>=13)break;
            }
            std::this_thread::sleep_for(2ms);
        }
        auto* c=world.get_chunk(0,0,0);auto* e=world.get_block_entity(4,2,4);
        if(!c||c->get_block(8,2,4)!=Block_Types::Prismarine_Bricks||c->get_block(5,2,4)!=Block_Types::Glowstone)return 14;
        if(!e||e->slots.empty()||e->slots[0].type!=Block_Types::Cobblestone||e->slots[0].count!=7||e->slots[0].custom_name!="ORGASM-proof")return 15;
        if(afterLight!=beforeLight)return 16;
    }
    Region_File::forget_under(reopened.working());reopened.close();
    std::sort(owner.begin(),owner.end());
    std::cout<<"RELEASE_GUARD wall, named chest 7x ORGASM-proof, block light "<<int(beforeLight)<<"->"<<int(afterLight)<<" retained after unload+checkpoint+reopen; owner_p99_ms="<<owner[std::min(owner.size()-1,owner.size()*99/100)]<<" owner_max_ms="<<owner.back()<<" durable_save_ms="<<durableMs<<'\n';
}
