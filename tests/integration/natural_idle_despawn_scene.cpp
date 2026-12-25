#include "entities/hostile/Natural_Hostile_Despawn.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Mobs_Update.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace D=Natural_Hostile_Despawn;namespace W=Wild_Mob_Save;using K=Hostile_Kind;using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record row(K k,glm::vec3 p,unsigned ticks,std::string name={}){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(k);r.tier=2;r.position=p;r.hp=10;r.natural_ambient=true;r.natural_idle=uint16_t(ticks);r.custom_name=std::move(name);ck(W::valid(r),"row");return r;
}
static void native(){
    uint16_t ticks=0;
    for(unsigned i=0;i<600;++i)ck(!D::advance_idle(ticks,true,0)&&ticks==i+1,"grace");
    unsigned successes=0;for(unsigned r=0;r<800;++r){ticks=600;successes+=D::advance_idle(ticks,true,r);ck(ticks==600,"saturation");}
    ck(successes==1,"1/800");ticks=600;ck(!D::advance_idle(ticks,false,0)&&ticks==0,"near reset");
    ck(!D::outside_soft({32,0,0},{0,0,0})&&D::outside_soft({32.1f,0,0},{0,0,0}),"soft boundary");
    for(unsigned n=0;n<=600;++n){
        auto r=row(K::Zombie,{8,7,8},n);std::ostringstream fast,legacy;ck(W::write_fast_row(fast,r,23),"fast");W::write_legacy_row(legacy,r,23);ck(fast.str()==legacy.str(),"byte exact");
        W::Record loaded;std::istringstream in(fast.str());ck(W::read(in,loaded,23)&&loaded.natural_idle==n,"exact phase");
        if(n){std::ostringstream old;W::write(old,r,22);ck(!old,"no lost phase");}
    }
    auto bad=row(K::Zombie,{8,7,8},0);bad.natural_idle=601;ck(!W::valid(bad),"cap");bad.natural_idle=5;bad.natural_ambient=false;ck(!W::valid(bad),"unmarked");
    auto r=row(K::Zombie,{8,7,8},599);W::Store s;s.add(r);ck(s.has_natural_idle(),"counter");std::ostringstream a,b;s.save_sleeping(a,23,[](auto&){return true;});s.save_sleeping(b,23,[](auto&){return true;});ck(a.str()==b.str(),"cached phase");s.wake({8,7,8},32,4,[](auto&x){return x.natural_idle==599;});ck(!s.has_natural_idle()&&!s.count(),"wake counter");
    std::cout<<"PASS 600 active-tick grace, exact 1/800, 601 phase roundtrips, reset, validation/cache/wake\n";
}
static std::string snapshot(Mobs_Update& m){std::ostringstream out;m.save_wild(out);ck(bool(out),"owner snapshot");return out.str();}
static W::Record current(Mobs_Update& m){W::Store s;std::istringstream in(snapshot(m));s.load(in);ck(s.count()==1,"one actor");W::Record record;s.each([&](const auto&r){record=r;});return record;}
static void native_owner(const fs::path& root){
    ck(fs::create_directories(root),"fresh owner");
    World_File f(root/"world.json");World_Settings s;s.generation_algorithm=9;s.seed=31337;s.dimension="superflat";ck(f.save(s),"world");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,6,z,B::Stone);auto key=gen->get_storage_key();ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(8.5f,7,8.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mob_Player_View v;v.position={50.5f,7,8.5f};v.survival=false;v.natural_spawning=false;v.night=true;v.sky_brightness=0;v.spawn_radius=96;
    Dropped_Item_Manager drops;Mobs_Update m;m.set_hostiles_enabled(true);std::ostringstream out;out<<W::v23_magic<<'\n';W::write(out,row(K::Spider,{8.5f,7,8.5f},597),23);std::istringstream seeded(out.str());m.load_wild(seeded);
    unsigned bodies=0;for(int i=0;i<20&&!bodies;++i){m.update_tick(.05f,v,w,drops);m.visit_pressure_bodies([&](auto,float){++bodies;});}ck(bodies==1&&current(m).natural_idle==597,"creative wake doesn't advance");
    v.survival=true;for(unsigned n=598;n<=600;++n){m.update_tick(.05f,v,w,drops);ck(current(m).natural_idle==n,"exact active phase");}
    const auto saved=snapshot(m);ck(saved.starts_with(W::v23_magic),"adaptive phase");
    Mobs_Update restored;restored.set_hostiles_enabled(true);std::istringstream read(saved);restored.load_wild(read);
    v.position={1000,7,1000};for(int i=0;i<100;++i)restored.update_tick(.05f,v,w,drops);ck(current(restored).natural_idle==600,"unloaded phase frozen");
    v.position={8.5f,7,8.5f};for(int i=0;i<20&&current(restored).natural_idle!=0;++i)restored.update_tick(.05f,v,w,drops);ck(current(restored).natural_idle==0&&current(restored).natural_ambient,"near resets after reopen");ck(snapshot(restored).starts_with(W::v22_magic),"adaptive fallback");
    ck(drops.get_items().empty(),"no false reward");std::cout<<"PASS actual active phase 597->600, unloaded 100 ticks frozen, near reopen resets V23 to V22\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    if(mode=="native-owner"){ck(argc==3,"owner path");native_owner(argv[2]);return 0;}
    ck(argc==3,"path");fs::path root=argv[2];
    if(mode=="verify"){
        std::ifstream in(root/"wild_mobs.txt");W::Store s;s.load(in);unsigned near=0,named=0;
        s.each([&](auto&r){ck(r.kind!=unsigned(K::Spider),"idle spider removed");if(r.kind==unsigned(K::Zombie)){ck(r.natural_idle==0,"near timer reset");++near;}if(r.kind==unsigned(K::Skeleton)){ck(r.custom_name=="Named"&&r.natural_idle==0,"named control");++named;}});
        ck(near==1&&named==1&&s.count()==2,"two protected controls");std::ifstream di(root/"dropped_items.txt");Dropped_Item_Manager d;if(di)ck(d.load(di),"drops");ck(d.get_items().empty(),"no loot");
        std::cout<<"PASS real idle despawn, near and named controls, no loot\n";return 0;
    }
    ck(mode=="seed"&&fs::create_directories(root),"fresh");World_Settings s;s.name="Idle despawn";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator gen("Classic",s.seed,Dimension_Id::Overworld);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,0,z,B::Stone);auto key=gen.get_storage_key();for(int cx:{0,1})ck(f.save_chunk(cx,22,0,key,grid),"platform");ck(f.flush_chunks(key),"flush");
    std::ofstream out(root/"wild_mobs.txt");out<<W::v23_magic<<'\n';W::write(out,row(K::Spider,{55.5f,705,16.5f},600),23);W::write(out,row(K::Zombie,{8.5f,705,8.5f},600),23);W::write(out,row(K::Skeleton,{55.5f,705,21.5f},600,"Named"),23);ck(bool(out),"rows");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
