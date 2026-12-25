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
static constexpr V feet{8.5f,6.19f,10.5f};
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
        World_Settings s;ck(f.load(s)&&s.player_burn_v1==0,"player fire cleared and saved");
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"section saved");
        ck(b.get(8,6,10)==Cauldron_Logic::block&&b.get_meta(8,6,10)==2,"exactly one water level spent");
        ck(b.get_meta(12,6,10)==4&&b.get_meta(16,6,10)==0&&b.get_meta(20,6,10)==1,"other bowls untouched");
        if(s.player_vitals)ck(s.player_vitals->health==20,"no residual fire damage");
        std::cout<<"PASS saved player extinguished, exactly one water level, untouched controls\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Quench Bowl";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=feet.x;s.player_y=feet.y;s.player_z=feet.z;
    Player_Burn::State fire;fire.advance(4,0);s.player_burn_v1=fire.pack();s.day_time=.75f;ck(f.save(s),"world");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<6;++y)b.set(x,y,z,B::Stone);
    for(auto [x,m]:std::array<std::pair<int,uint8_t>,4>{{{8,3},{12,4},{16,0},{20,1}}}){b.set(x,6,10,Cauldron_Logic::block);b.set_meta(x,6,10,m);}
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"fixture");
    if(mode=="seed")return 0;
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(12,6,10);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    auto level=[&](int x){return w.get_block_meta_world(x,6,10);};
    Status_Effects ember;ck(ember.ignite_ember(),"ignite");
    ck(Ember_Arrow::pulse(w,ember,feet,1.f,false)==0&&!ember.ember_burning()&&level(8)==2,"actual ember owner quench");
    ck(Ember_Arrow::pulse(w,ember,feet,1.f,false)==0&&level(8)==2,"no repeat consumption");
    ck(ember.ignite_ember(),"ignite next body");
    ck(Ember_Arrow::pulse(w,ember,{8.06f,6.19f,10.5f},1.f,false)==1&&level(8)==2,"dry rim does not extinguish");
    ember.clear_ember();ck(ember.ignite_ember(),"ignite innate");
    ck(Ember_Arrow::pulse(w,ember,feet,1.f,false,true)==0&&level(8)==2,"fire immunity does not consume");
    ck(ember.ignite_ember(),"ignite lava");
    ck(Ember_Arrow::pulse(w,ember,{12.5f,6.19f,10.5f},1.f,false)==1&&level(12)==4,"lava untouched");
    ck(!Q::consume(w,{16.5f,6.19f,10.5f})&&level(16)==0,"empty untouched");
    ck(!Q::consume(w,{20.5f,6.5f,10.5f})&&level(20)==1,"above shallow water");
    ck(Q::consume(w,{20.5f,6.19f,10.5f})&&level(20)==0,"last level consumed");
    ck(!Q::consume(w,{100000.f,6.19f,10.5f}),"unknown not generated");
    std::cout<<"PASS actual ember owner, one level per body, rim/lava/empty/shallow/immune/unknown guards\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
