// From source: python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/tide_tread_movement.cpp
// From BUILD: /abs/OUT /abs/new-scratch-world (only disposable saves).
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/player/Player.h"
#include "physics/Liquid_Physics.h"
#include "world/enchanting/Tide_Tread.h"
#include "world/enchanting/Enchanting.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/fluids/Waterlogged.h"
#include <cassert>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
namespace fs=std::filesystem;
using B=Block_Types;
using namespace std::chrono_literals;
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto path=fs::absolute(argv[1]);
    assert(!fs::exists(path)&&fs::create_directories(path));
    World_Settings st;st.seed=31337;st.dimension="superflat";st.generation_algorithm=9;
    World_File file(path/"world.json");assert(file.save(st));
    auto generator=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    generator->set_generation_algorithm(9);
    Chunk_Manager chunks(1,false);
    chunks.set_world_generator(generator);chunks.set_world_storage(file,generator->get_storage_key());
    chunks.set_vertical_radius(1);
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");assert(atlas);chunks.set_texture_atlas(*atlas);
    constexpr glm::vec3 feet{12.5f,8.f,8.5f},origin{6.5f,9.15f,8.5f},velocity{24.f,0.f,0.f};
    const auto ready_by=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<ready_by){
        chunks.update_player_position(feet.x,feet.y,feet.z);std::this_thread::sleep_for(9ms);
    }
    assert(chunks.is_chunk_loaded(0,0,0));
    const auto set=[&](int x,int y,int z,B type){
        if(chunks.get_block_world(x,y,z)!=type)assert(chunks.set_block_world(x,y,z,type));
        assert(chunks.get_block_world(x,y,z)==type);
    };
    for(int x=3;x<=27;++x)for(int z=6;z<=10;++z){
        set(x,7,z,B::Stone);
        for(int y=8;y<=11;++y)set(x,y,z,B::Air);
    }



    const auto near=[](float a,float b){return std::abs(a-b)<.00015f;};
    const auto run=[&](glm::vec3 start,int rank,bool ground,bool idle=false,bool slow=false,bool fly=false){
        Player p;p.set_position(start);p.set_flying(fly);
        if(ground){
            p.update(.05f,chunks);
            assert(p.is_on_ground());
        }
        p.set_tide_tread_level(rank);
        if(slow)p.effects().apply(Status_Effect::Slowness,5.f,0);
        p.set_movement_input({idle?0.f:1.f,0.f,false,false,false},{1.f,0.f,0.f},{0.f,0.f,1.f});
        p.update(.05f,chunks);
        return p.get_velocity();
    };
    constexpr glm::vec3 start(12.5f,8.f,8.5f);
    const auto medium=[&](B b,int y0,int y1){
        for(int x=10;x<=15;++x)for(int y=y0;y<=y1;++y)set(x,y,8,b);
    };
    const auto meta=[&](int x,int y,int z,std::uint8_t m){
        if(chunks.get_block_meta_world(x,y,z)!=m)assert(chunks.set_block_meta_world(x,y,z,m));
        assert(chunks.get_block_meta_world(x,y,z)==m);
    };
    const float dry=run(start,0,true).x;
    assert(dry>1.f&&near(dry,run(start,3,true).x));
    medium(B::Water,8,10);
    const auto base=run(start,0,true);
    assert(near(base.x,dry*.45f));
    assert(Liquid_Physics::tide_tread_water(chunks,start,1.8f));
    for(int r=1;r<=3;++r){
        const float f=.45f+.55f*r/3.f;
        const float a=.45f+.55f*r/6.f;
        const auto on=run(start,r,true),off=run(start+glm::vec3(0,.25f,0),r,false);
        const auto off_base=run(start+glm::vec3(0,.25f,0),0,false);
        assert(near(on.x,dry*f)&&near(off.x,dry*a)&&near(on.y,base.y)&&near(off.y,off_base.y));
        assert(near(run(start,r,true,false,true).x,on.x*.8f));
        assert(near(run(start,r,true,true).x,0.f));
        std::cout<<"WATER rank "<<r<<" grounded "<<on.x<<" afloat "<<off.x<<" B/s\n";
    }
    assert(glm::length(run(start,0,false,false,false,true)-run(start,3,false,false,false,true))<.00015f);
    meta(13,8,8,3);
    auto current=run(start,0,true,true),enchanted_current=run(start,3,true,true);
    assert(current.x>0.001f&&glm::length(current-enchanted_current)<.00015f);
    assert(near(run(start,3,true).x-current.x,dry));
    meta(13,8,8,0);
    medium(B::Lava,8,10);
    assert(!Liquid_Physics::tide_tread_water(chunks,start,1.8f));
    assert(near(run(start,0,true).x,run(start,3,true).x));
    medium(B::Air,8,10);
    medium(B::Water,8,8);
    // Body still lies in the raw block but its sample point is above the real 7/8 surface.
    assert(Liquid_Physics::sample(chunks,start,1.8f).body_in_liquid);
    assert(!Liquid_Physics::tide_tread_water(chunks,start,1.8f));
    assert(near(run(start,0,true).x,run(start,3,true).x));
    assert(!Liquid_Physics::tide_tread_water(chunks,{2000.5f,8.f,2000.5f},1.8f));
    set(12,8,8,B::Oak_Slab);
    meta(12,8,8,Waterlogged::bit);
    assert(!Liquid_Physics::tide_tread_water(chunks,start,1.8f));
    const auto waterlogged_top=start+glm::vec3(0,.5f,0);
    assert(Liquid_Physics::tide_tread_water(chunks,waterlogged_top,1.8f));
    assert(run(waterlogged_top,3,true).x>run(waterlogged_top,0,true).x);
    set(12,9,8,B::Lava);
    assert(!Liquid_Physics::tide_tread_water(chunks,waterlogged_top,1.8f));
    std::cout<<"PASS loaded owner, dry/lava, surface and waterlogged collision gaps, flow/vertical/flying unchanged.\n";
}
