#include "core/game/Difficulty_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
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
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=9;st.dimension="superflat";ck(f.save(st),"settings");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");

    Mob_Player_View player;player.position={12.5f,7.f,12.5f};player.night=true;player.sky_brightness=0.f;player.survival=true;
    auto strike=[&](int difficulty,B egg){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        player.difficulty=difficulty;
        ck(mobs.spawn_from_egg(egg,{11.5f,7.f,12.5f},w),"spawn real mob");
        for(int n=0;n<160;++n){
            auto hit=mobs.update_tick(.05f,player,w,drops);
            if(hit.player_damage>0){ck(hit.player_hits.size()==1,"single ordinary strike");return hit.player_damage;}
        }
        throw std::runtime_error("no ordinary hit");
    };
    for(B egg:{B::Zombie_Spawn_Egg,B::Spider_Spawn_Egg}){
        const int normal=strike(Difficulty_Rules::normal,egg);
        const int easy=strike(Difficulty_Rules::easy,egg);
        const int hard=strike(Difficulty_Rules::hard,egg);
        ck(easy==Difficulty_Rules::hostile_damage(normal,Difficulty_Rules::easy)&&
           hard==Difficulty_Rules::hostile_damage(normal,Difficulty_Rules::hard),"difficulty scales actual hostile attack");
        std::cout<<"PASS "<<int(egg)<<" melee Easy/Normal/Hard: "<<easy<<"/"<<normal<<"/"<<hard<<" HP.\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
