#include "entities/player/Player.h"
#include "entities/player/Player_Vitals.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <cmath>
using B=Block_Types;using namespace std::chrono_literals;namespace V=Player_Vitals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V::State seed{12,12,0,0,0,0,0,0,.75f};
static void codec(){
    ck(V::decode("PV1 9 12 2.25 1.5 0 0.5 0")==V::State{9,12,2.25f,1.5f,0,.5f,0,15,0},"PV1 gets initial air");
    ck(V::decode(V::encode(seed))==seed,"zero air/phase exact");
    for(int i=1;i<1001;++i){
        V::State s=seed;if(i%2){s.air=float(i%150)/10.f;s.drown_timer=0;}else s.drown_timer=float(i%99)/100.f;
        ck(V::decode(V::encode(s))==s,"exact oxygen state");
    }
    for(auto t:{"PV2 12 12 0 0 0 0 0 -1 0","PV2 12 12 0 0 0 0 0 16 0","PV2 12 12 0 0 0 0 0 1 0.5","PV2 12 12 0 0 0 0 0 0 1","PV2 12 12 0 0 0 0 0 0 nan","PV2 12 12 0 0 0 0 0 0"}){
        ck(!V::decode(t),"invalid oxygen rejected");
    }
}
int main(int argc,char**argv)try{
    codec();ck(argc==3,"mode path");const std::string mode=argv[1];const std::filesystem::path root=argv[2];World_File file(root/"world.json");World_Settings s;
    if(mode.starts_with("verify")){
        ck(file.load(s)&&s.player_vitals,"saved vitals");
        const auto expected=mode=="verify-first"?10:8;
        ck(s.player_vitals->health==expected&&s.player_vitals->air==0.f&&s.player_vitals->drown_timer>=0.f&&s.player_vitals->drown_timer<1.f,"saved underwater health and phase");
        std::cout<<"PASS saved "<<V::encode(*s.player_vitals)<<".\n";return 0;
    }
    ck(std::filesystem::create_directory(root)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"fresh fixture and atlas");
    s.name="Player breath";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705.f;s.player_z=16.5f;s.player_vitals=seed;ck(file.save(s),"saved breath");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=14;x<=18;++x)for(int z=14;z<=18;++z){
        for(int y=1;y<=3;++y)b.set(x,y,z,(x==14||x==18||z==14||z==18)?B::Stone:B::Water);
        b.set(x,4,z,B::Stone);
    }
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"sealed pool");
    if(mode=="seed"){std::cout<<"PASS underwater world seeded.\n";return 0;}
    ck(mode=="native","mode");
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,705,16.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    Player p;p.set_fall_damage_enabled(true);p.set_hunger_enabled(true);
    auto move=[&](glm::vec3 q){p.set_position(q);p.reset_velocity();p.reset_fall_tracking();};
    move({2048.5f,705,2048.5f});ck(p.restore_vitals(seed),"restore unknown");
    ck(!Liquid_Physics::sample(w,p.get_position(),p.get_height()).head_resident,"unknown head");
    p.update(.30f,w);ck(p.vitals_snapshot().air==0.f&&p.vitals_snapshot().drown_timer==.75f&&p.get_health()==12,"unknown head freezes air and phase, no damage");
    move({16.5f,705,16.5f});ck(p.restore_vitals(seed),"restore wet");auto wet=Liquid_Physics::sample(w,p.get_position(),p.get_height());ck(wet.head_resident&&wet.head_in_liquid,"known wet head");
    p.update(.30f,w);ck(p.get_health()==10&&p.get_air()==0.f&&std::abs(p.vitals_snapshot().drown_timer-.05f)<.001f,"actual resumed drowning");
    move({8.5f,705,8.5f});ck(p.restore_vitals(seed),"restore dry");
    p.update(.10f,w);ck(p.get_health()==12&&std::abs(p.get_air()-1.f)<.001f&&p.vitals_snapshot().drown_timer==0.f,"known air restores normally");
    p.respawn({8.5f,705,8.5f});ck(p.vitals_snapshot()==V::State{},"death clears oxygen");
    std::cout<<"PASS actual unknown-head freeze, drowning phase, known air and death reset; PV1 and 1000 PV2 rows.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
