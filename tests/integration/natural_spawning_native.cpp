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
    auto count=[](Mobs_Update& mobs){
        std::stringstream ss;mobs.save_wild(ss);W::Store store;store.load(ss);return store.count();
    };
    Mobs_Update m;m.set_hostiles_enabled(true);Dropped_Item_Manager drops;
    Mob_Player_View player;player.position={12.5f,7.f,12.5f};player.overworld=true;player.night=true;player.sky_brightness=0.f;player.survival=true;player.spawn_radius=32.f;player.natural_spawning=false;
    for(int t=0;t<120;++t)m.update_tick(.05f,player,w,drops);
    ck(count(m)==0,"no ambient spawn from empty world while disabled");
    ck(m.spawn_from_egg(B::Pig_Spawn_Egg,{12.5f,7.f,14.5f},w),"manual pig egg");
    ck(m.spawn_from_egg(B::Zombie_Spawn_Egg,{11.5f,7.f,12.5f},w),"manual hostile egg");
    ck(m.summon_skeletons(1,{12,7,12})==1,"manual command admission");
    ck(count(m)==3,"three manual actors");
    for(int t=0;t<120;++t)m.update_tick(.05f,player,w,drops);
    ck(count(m)==3,"disabled rule keeps three resident or sleeping actors");
    std::stringstream save;m.save_wild(save);Mobs_Update restored;restored.set_hostiles_enabled(true);restored.load_wild(save);
    Dropped_Item_Manager untouched;
    for(int t=0;t<120;++t)restored.update_tick(.05f,player,w,untouched);
    ck(count(restored)==3,"saved actors restored without natural admission");
    player.natural_spawning=true;
    for(int t=0;t<600&&count(m)==3;++t)m.update_tick(.05f,player,w,drops);
    ck(count(m)>3,"ambient admissions resume on enable");
    const auto provenance=[](Mobs_Update& actors){
        std::stringstream ss;actors.save_wild(ss);W::Store store;store.load(ss);
        unsigned natural=0,manual=0;store.each([&](const W::Record&r){
            if(r.group==W::Group::Hostile){if(r.natural_ambient)++natural;else ++manual;}
        });return std::pair{natural,manual};
    };
    ck(provenance(restored).first==0&&provenance(restored).second==2,"manual egg and command not marked ambient");
    for(int t=0;t<600&&provenance(m).first==0;++t)m.update_tick(.05f,player,w,drops);
    ck(provenance(m).first>0,"actual natural hostile admission marked");
    std::cout<<"PASS live natural hostile provenance "<<provenance(m).first<<" and explicit owner admission\n";
    std::cout<<"PASS natural spawning disabled without actors, three manual actors stay and restore, enabled count "<<count(m)<<"\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
