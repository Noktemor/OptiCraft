#include "world/logic/Cauldron_Quench.h"
#include "entities/effects/Ember_Arrow.h"
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Player_Burn.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::vec3;using namespace std::chrono_literals;namespace Q=Cauldron_Quench;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V feet{12.5f,6.19f,10.5f};
static void controls(){
    for(uint8_t level=0;level<=7;++level){
        ck(Q::touches({.5f,.19f,.5f},level)==(level>=1&&level<=3),"water only");
        ck(!Q::touches({.06f,.19f,.5f},level)&&!Q::touches({.5f,.19f,.94f},level),"rim excluded");
        ck(!Q::touches({.5f,.98f,.5f},level),"above water excluded");
    }
    ck(Q::touches({.5f,.5f,.5f},2)&&!Q::touches({.5f,.5f,.5f},1),"real surface height");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");controls();
    const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);
    World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&Player_Burn::State::unpack(s.player_burn_v1).remaining()>0,"lava tail saved");
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"section saved");
        ck(b.get_meta(8,6,10)==3&&b.get_meta(12,6,10)==4&&b.get_meta(16,6,10)==0&&b.get_meta(20,6,10)==1,"liquid levels unchanged");
        ck(s.player_vitals&&s.player_vitals->health==16,"one ordinary lava contact hit");
        std::cout<<"PASS saved player lava hit, burn tail and untouched bowls\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Quench Bowl";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=feet.x;s.player_y=feet.y;s.player_z=feet.z;
    s.player_burn_v1=0;s.day_time=.75f;ck(f.save(s),"world");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<6;++y)b.set(x,y,z,B::Stone);
    for(auto [x,m]:std::array<std::pair<int,uint8_t>,4>{{{8,3},{12,4},{16,0},{20,1}}}){b.set(x,6,10,Cauldron_Logic::block);b.set_meta(x,6,10,m);}
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"fixture");
    if(mode=="seed")return 0;
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(12,6,10);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Status_Effects effects;
    const auto hit=[&](V p,float radius=.25f,float height=1.f){return Environment_Damage::contact_body(w,p,radius,height,effects);};
    ck(hit(feet)==4,"actual lava owner");
    ck(hit({12.04f,6.19f,10.5f},.05f)==0,"dry exterior");
    ck(hit({12.5f,6.9f,10.5f})==0,"above lava surface");
    ck(hit({8.5f,6.19f,10.5f})==0&&hit({16.5f,6.19f,10.5f})==0,"water and empty harmless");
    effects.set_equipment_fire_resistance(true);ck(hit(feet)==0,"fire resistance");effects.set_equipment_fire_resistance(false);
    ck(w.set_block_world(24,6,10,B::Lava),"ordinary lava control");ck(hit({24.5f,6.19f,10.5f})==4,"ordinary lava unchanged");
    ck(w.set_block_world(26,6,10,B::Fire),"ordinary fire control");ck(hit({26.5f,6.19f,10.5f})==1,"ordinary fire unchanged");
    ck(hit({100000.f,6.19f,10.5f})==0,"unknown not generated");
    std::cout<<"PASS actual heat owner, lava bowl, dry rim, water/empty, immunity, ordinary lava/fire, unknown\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
