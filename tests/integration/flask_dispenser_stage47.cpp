#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Shapes.h"
#include "world/fluids/Waterlogged.h"
#include "world/generation/World_Generator.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/storage/World_File.h"

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <thread>

using B=Block_Types;
using V=glm::ivec3;
constexpr int y=8,z=10;
constexpr int xs[]{9,14,19,24};
constexpr uint8_t wet=Waterlogged::bit|Half_Block::upper_bit;
B type(Chunk_Manager& w,int x){return w.get_block_world(x,y,z);}
uint8_t meta(Chunk_Manager& w,int x){return w.get_block_meta_world(x,y,z);}
int main(int argc,char** argv){
    assert(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const bool setup=std::string_view(argv[1])=="setup";
    const auto path=std::filesystem::path(argv[2]);
    std::filesystem::create_directories(path);
    const World_File file(path/"world.json");
    World_Settings st;st.name="AutoTest";st.seed=31337;st.generation_algorithm=6;st.dimension="superflat";
    st.has_player_position=true;st.player_x=16.5f;st.player_y=8.f;st.player_z=6.5f;
    if(setup)assert(file.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(6);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(10.5f,9.f,10.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    assert(w.is_chunk_loaded(0,0,0));
    if(setup){
        assert(w.set_block_world(16,y-1,6,B::Stone));
        constexpr B targets[]{B::Stone_Slab,B::Dirt,Cauldron_Logic::block,B::Grass};
        constexpr uint8_t metas[]{wet,0,3,0};
        for(std::size_t i=0;i<4;++i){
            const int x=xs[i];
            assert(w.set_block_world(x,y,z,B::Copper_Dispenser,1));
            auto* e=w.get_block_entity(x,y,z); assert(e);
            e->slots[0]={i%2==0?B::Empty_Flask:B::Water_Flask,1};
            assert(w.set_block_world(x+1,y,z,targets[i],metas[i]));
            assert(w.set_block_world(x+1,y-1,z,B::Stone));
        }
        assert(w.save_all());
    }else{
        constexpr B expected_items[]{B::Water_Flask,B::Empty_Flask,B::Air,B::Air};
        constexpr B expected_targets[]{B::Stone_Slab,B::Mud,Cauldron_Logic::block,B::Grass};
        for(std::size_t i=0;i<4;++i){
            const int x=xs[i]; assert(type(w,x)==B::Copper_Dispenser);
            const auto* e=w.get_block_entity(x,y,z); assert(e);
            if(expected_items[i]==B::Air)assert(e->slots[0].is_empty());
            else assert(e->slots[0].type==expected_items[i]&&e->slots[0].count==1);
            assert(type(w,x+1)==expected_targets[i]);
        }
        assert(meta(w,xs[0]+1)==wet && meta(w,xs[2]+1)==3);
        std::cout<<"PASS wet slab unchanged with full output; dirt becomes mud with empty output; cauldron and grass bypass special cases."<<std::endl;
    }
}
