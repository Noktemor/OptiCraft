#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <cmath>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh fixture");
    World_File f(path/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(8,7,8);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int mode=0;mode<3;++mode){
        std::stringstream input;input<<W::magic<<'\n';
        for(int i=0;i<6;++i){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.hp=20;r.tier=2;
            float a=float(i)*1.04719755f;r.position={8.5f+1.7f*std::cos(a),7,8.5f+1.7f*std::sin(a)};r.custom_name="Fire test "+std::to_string(i);
            if(mode!=2){Status_Effects e;ck(e.ignite_ember(),"embers");r.effects=e.serialize();}
            if(mode==1)r.equip[0]=95;W::write(input,r);
        }
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);mobs.load_wild(input);Dropped_Item_Manager drops;
        Mob_Player_View view;view.position={8.5f,7,8.5f};view.alive=true;view.survival=true;view.health=20;view.overworld=false;view.night=true;view.sky_brightness=0;view.natural_spawning=false;view.difficulty=2;
        unsigned hits=0,tagged=0;
        for(int n=0;n<240;++n){
            auto result=mobs.update_tick(.05f,view,w,drops);
            for(const auto& hit:result.player_hits)if(hit.body_contact&&hit.damage>0){++hits;if(hit.affliction==Melee_Affliction::Zombie_Fire)++tagged;}
        }mobs.shutdown();
        ck(hits>10,"real hostile melee");ck(mode==0?tagged>0:tagged==0,"fire only on burning unarmed real contacts");
        std::cout<<"mode "<<mode<<" contacts "<<hits<<" tagged "<<tagged<<'\n';
    }
    std::cout<<"PASS actual Mobs_Update player-hit tag from live melee, armed/unlit negative controls.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
