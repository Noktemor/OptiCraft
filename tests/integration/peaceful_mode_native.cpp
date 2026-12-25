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
    Mobs_Update mobs;auto counts=[&]{
        std::stringstream ss;mobs.save_wild(ss);W::Store store;store.load(ss);
        unsigned hostile=0,pigs=0;store.each([&](const auto&r){hostile+=W::hostile_record(r);pigs+=r.group==W::Group::Pig;});
        return std::pair(hostile,pigs);
    };
    std::stringstream seed;seed<<W::magic<<'\n';
    W::Record zombie;zombie.group=W::Group::Hostile;zombie.kind=unsigned(Hostile_Kind::Zombie);zombie.hp=20;zombie.position={10.5f,7.f,10.5f};
    W::Record pig;pig.group=W::Group::Pig;pig.hp=10;pig.position={14.5f,7.f,14.5f};
    W::write(seed,zombie,10);W::write(seed,pig,10);mobs.load_wild(seed);
    ck(counts()==std::pair(1u,1u),"legacy sleeping zombie and pig");
    mobs.set_peaceful_mode(true);
    ck(mobs.peaceful_mode()&&counts()==std::pair(0u,1u),"peaceful purges sleeping hostiles only");
    ck(!mobs.spawn_from_egg(B::Zombie_Spawn_Egg,{10.5f,7.f,10.5f},w)&&mobs.summon_zombies(1,{10,7,10})==0,"hostile egg and command blocked");
    ck(mobs.spawn_from_egg(B::Pig_Spawn_Egg,{18.5f,7.f,14.5f},w)&&counts()==std::pair(0u,2u),"passive egg still allowed");
    mobs.set_peaceful_mode(false);ck(mobs.spawn_from_egg(B::Zombie_Spawn_Egg,{10.5f,7.f,10.5f},w),"normal permits real egg");
    ck(mobs.summon_skeletons(1,{10,7,10})==1&&counts()==std::pair(2u,2u),"two live ordinary hostiles");
    mobs.set_peaceful_mode(true);ck(counts()==std::pair(0u,2u),"switch removes active hostiles without harming animals");
    std::stringstream old;old<<W::magic<<'\n';W::write(old,zombie,10);W::write(old,pig,10);mobs.load_wild(old);
    ck(counts()==std::pair(0u,2u),"loading old hostile records under peaceful purges them; existing active pig and loaded passive remain");
    std::cout<<"PASS real dormant/live hostile ownership, reversible mode and passive admission\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
