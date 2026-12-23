// Headless, production-linked movement and hostile vision test. Pass one new scratch
// world path; no render context or player world is used.
// From source: python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/corruption_behavior.cpp
// Then from BUILD: /absolute/path/OUT /absolute/path/to/new-scratch-world
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "world/crafting/Recipe.h"
#include "world/combat/Shield_Guard.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs=std::filesystem;
using B=Block_Types;
using Mark=Rime_Archer::Arrow_Mark;
using namespace std::chrono_literals;

#include "world/crafting/Infusion.h"
#include "mobs/Effect_Perception.h"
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


    const auto transformed=[](B input){
        const auto t=Infusion::batch_result(input,B::Fermented_Spider_Eye);
        auto p=potion_of(t);assert(p);return *p;
    };
    const auto slow=transformed(drink_variant(B::Potion_Speed));
    const auto veil=transformed(drink_variant(B::Potion_Night));
    assert(slow.effect==Status_Effect::Slowness&&veil.effect==Status_Effect::Invisibility);
    const auto run=[&](const Potion_Info* received){
        Player p;p.set_position({8.5f,8.f,8.5f});
        if(received)p.effects().apply(received->effect,received->duration,received->amplifier);
        for(int i=0;i<20;i++){
            p.set_movement_input({1,0,false,false,false},{1,0,0},{0,0,1});
            p.update(.05f,chunks);
        }
        assert(p.is_on_ground());
        return p.get_position().x-8.5f;
    };
    const float normal=run(nullptr),slower=run(&slow);
    assert(normal>1.f&&std::abs(slower/normal-.8f)<.0001f);
    std::cout<<"WALK actual Player::update one second normal "<<normal<<" vs brewed Slowness "<<slower<<"\n";
    const glm::vec3 zed{8.5f,8.f,8.5f};
    const auto recorded=[](const Mobs_Update& m){
        std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());std::string line;
        assert(std::getline(in,line)&&line==Wild_Mob_Save::v9_magic);
        while(std::getline(in,line)){
            std::istringstream row(line);Wild_Mob_Save::Record r;
            assert(Wild_Mob_Save::read(row,r,9));
            if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(Hostile_Kind::Zombie))return r;
        }
        assert(false);return Wild_Mob_Save::Record{};
    };
    const auto look=[&](float distance,const Potion_Info* received,bool obstructed){
        Player p;p.set_position(zed+glm::vec3(distance,0.f,0.f));
        if(received)p.effects().apply(received->effect,received->duration,received->amplifier);
        assert(p.effects().visibility_factor()==(received?.30f:1.f));
        for(int y=8;y<=10;++y)for(int z=7;z<=9;++z)set(10,y,z,obstructed?B::Stone:B::Air);
        Mobs_Update m;m.set_hostiles_enabled(true);
        assert(m.spawn_from_egg(B::Zombie_Spawn_Egg,zed,chunks));
        Dropped_Item_Manager drops;
        const auto initial=recorded(m);
        Mob_Player_View view;view.position=p.get_position();view.eye_height=p.get_eye_height();
        view.visibility_factor=p.effects().visibility_factor();view.overworld=false;view.night=true;view.sky_brightness=0.f;view.survival=true;
        for(int i=0;i<4;++i)m.update_tick(.05f,view,chunks,drops);
        const auto after=recorded(m);
        return std::array<float,3>{initial.yaw,after.yaw,after.position.x-initial.position.x};
    };
    const auto ordinary=look(12.f,nullptr,false),concealed=look(12.f,&veil,false),
               near=look(4.f,&veil,false),wall=look(4.f,&veil,true);
    std::cout<<"DETECT yaw/displacement ordinary "<<ordinary[1]<<"/"<<ordinary[2]
             <<", concealed "<<concealed[1]<<"/"<<concealed[2]
             <<", close "<<near[1]<<"/"<<near[2]<<", wall "<<wall[1]<<"/"<<wall[2]<<"\n";
    const auto turn=[](const auto& r){return std::abs(r[1]-r[0]);};
    assert(turn(ordinary)>45.f&&turn(near)>45.f&&turn(concealed)<.01f&&turn(wall)<.01f);
    std::cout<<"PASS production movement, freshly brewed concealment in actual hostile acquisition, close detection and solid LOS.\n";
}
