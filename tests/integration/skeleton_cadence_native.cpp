#include "core/game/Difficulty_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Hostile_Mob.h"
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

    for(auto kind:{Hostile_Kind::Skeleton,Hostile_Kind::RimeArcher})for(bool seated:{false,true})
    for(int difficulty:{Difficulty_Rules::easy,Difficulty_Rules::normal,Difficulty_Rules::hard}){
        Hostile_Mob mob(kind,"cadence",{12.5f,7.f,18.5f},2,false);
        ck(mob.load_model(),"real archer");
        if(seated)ck(mob.seat_in_boat(7,{12.5f,7.f,18.5f},0),"actual boat owner");
        Hostile_Context ctx;ctx.player_position={12.5f,7.f,12.5f};ctx.player_seen=true;ctx.player_targetable=true;
        ctx.difficulty=difficulty;
        std::vector<int> shots;
        for(int n=0;n<300&&shots.size()<4;++n)if(mob.update(.05f,w,ctx).throw_potion)shots.push_back(n);
        ck(shots.size()==4,"four shots");
        const int interval=difficulty==Difficulty_Rules::hard?40:60;
        for(std::size_t i=1;i<shots.size();++i)ck(shots[i]-shots[i-1]==interval,"exact ranged period in ticks");
        ctx.player_seen=false;
        for(int n=0;n<100;++n)ck(!mob.update(.05f,w,ctx).throw_potion,"no shot while target is occluded");
        std::cout<<"PASS kind "<<int(kind)<<" seated "<<seated<<" difficulty "<<difficulty<<": 4 actual shots, interval "<<interval<<" ticks.\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
