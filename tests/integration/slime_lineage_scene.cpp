#include "entities/hostile/Hostile_Mob.h"
#include "entities/hostile/Hostile_Extras.h"
#include "mobs/Environmental_Death.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <chrono>
#include <thread>
#include <stdexcept>
#include <cstdlib>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Hostile_Kind;using V=glm::vec3;
static constexpr const char* name="Fission \"lineage\"";
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record parent(V p){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::Slime);r.tier=2;r.hp=1;r.position=p;r.custom_name=name;r.natural_ambient=true;ck(W::valid(r),"parent");return r;
}
static std::string snapshot(Mobs_Update&m){std::ostringstream o;m.save_wild(o);ck(bool(o),"snapshot");return o.str();}
static bool inspect(std::string text,unsigned count,bool allow_pending){
    std::istringstream in(text);W::Store store;store.load(in);unsigned children=0,pending=0;
    store.each([&](const W::Record&r){
        ck(r.kind==unsigned(K::Slime)&&r.natural_ambient&&r.custom_name==name,"same lineage and identity");
        if(r.group==W::Group::PendingSplit){ck(allow_pending&&r.tier==2&&r.split_children==count&&r.hp==0,"exact durable intent");++pending;}
        else{ck(r.group==W::Group::Hostile&&r.tier==1&&!r.split_children&&!r.natural_idle,"new medium offspring");++children;}
    });
    ck((allow_pending&&pending==1&&children==0)||(pending==0&&children==count),"all or pending, never partial population");
    std::cout<<"PASS lineage count "<<count<<" children "<<children<<" pending "<<pending<<'\n';return pending!=0;
}
static void rules(){
    ck(!Hostile_Extras::child_count(0,0)&&Hostile_Extras::child_count(1,0)==2&&Hostile_Extras::child_count(1,1)==3&&Hostile_Extras::child_count(2,2)==4,"stock roll");
    unsigned cases=0;
    for(unsigned tier:{1u,2u})for(unsigned count:{2u,3u,4u})for(bool named:{false,true})for(bool natural:{false,true}){
        auto r=W::pending_split({8,7,8},tier,count,named?name:"",natural);ck(W::valid(r),"valid split");
        std::ostringstream fast,legacy,old;ck(W::write_fast_row(fast,r,24),"fast");W::write_legacy_row(legacy,r,24);ck(fast.str()==legacy.str(),"exact");
        W::Record saved;std::istringstream in(fast.str());ck(W::read(in,saved,24)&&saved.split_children==count&&saved.custom_name==r.custom_name&&saved.natural_ambient==natural,"lineage roundtrip");
        W::write(old,r,23);ck(!old,"older refuses lost count");++cases;
    }
    auto old=W::pending_split({8,7,8},2);std::ostringstream row;W::write(row,old,23);std::istringstream in(row.str());W::Record restored;ck(W::read(in,restored,23)&&W::split_count(restored)==2&&!restored.natural_ambient,"legacy exactly two");
    for(unsigned count:{1u,5u}){auto bad=W::pending_split({8,7,8},2,count);ck(!W::valid(bad),"count bounds");}
    old.custom_name=name;ck(!W::valid(old),"legacy record cannot invent lineage");auto r=W::pending_split({8,7,8},2,4,name,true);
    W::Store s;s.add(r);ck(s.has_split_intents()&&s.has_natural_ambient(),"counters");std::ostringstream a,b;s.save_sleeping(a,24,[](auto&){return true;});s.save_sleeping(b,24,[](auto&){return true;});ck(a.str()==b.str(),"cache");
    s.wake({8,7,8},32,4,[](auto&){return true;});ck(!s.has_split_intents()&&!s.has_natural_ambient()&&!s.count(),"wake decrements");
    struct Mock{unsigned id;};std::vector<std::unique_ptr<Mock>> v;v.push_back(std::make_unique<Mock>(0));
    ck(!Environmental_Death::publish_split(v,4,[](unsigned i)->std::unique_ptr<Mock>{if(i==2)throw Environmental_Death::Retry_Split{};return std::make_unique<Mock>(i+1);})&&v.size()==1,"failed model all-or-nothing");
    ck(Environmental_Death::publish_split(v,4,[](unsigned i){return std::make_unique<Mock>(i+1);})&&v.size()==5&&v.back()->id==4,"retry four exactly");
    ck(!Environmental_Death::publish_split(v,5,[](unsigned i){return std::make_unique<Mock>(i+1);})&&v.size()==5,"bounded staging");
    for(unsigned n:{2u,3u,4u}){std::string count=std::to_string(n);setenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT",count.c_str(),1);setenv("OPTICRAFT_CMDFILE","native-fixture",1);Hostile_Mob m(K::Slime,"parent",{0,7,0},2,false);ck(m.take_drowning_damage(100)&&m.split_children()==n,"once at lethal admission");ck(!m.take_drowning_damage(100)&&m.split_children()==n,"no reroll");}
    unsetenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT");unsetenv("OPTICRAFT_CMDFILE");
    std::cout<<"PASS "<<cases<<" lineage combinations, legacy default, staging retry and 2/3/4 lethal rolls\n";
}
static void native(const fs::path& root){
    rules();ck(fs::create_directories(root),"fresh");World_Settings s;s.dimension="superflat";s.seed=31337;s.generation_algorithm=9;World_File f(root/"world.json");ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);auto key=gen->get_storage_key();Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,6,z,B::Stone);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16.5f,7,16.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}ck(w.is_chunk_loaded(0,0,0),"resident");
    for(unsigned count:{2u,3u,4u}){
        Mobs_Update m;m.set_hostiles_enabled(true);std::ostringstream seeded;seeded<<W::v22_magic<<'\n';W::write(seeded,parent({12.5f,7,12.5f}),22);std::istringstream in(seeded.str());m.load_wild(in);
        Mob_Player_View v;v.position={16.5f,7,16.5f};v.survival=false;v.natural_spawning=false;v.night=true;v.sky_brightness=0;v.spawn_radius=96;
        Dropped_Item_Manager drops;V at{};unsigned bodies=0;for(int i=0;i<20&&!bodies;++i){m.update_tick(.05f,v,w,drops);m.visit_pressure_bodies([&](V p,float){at=p;++bodies;});}ck(bodies==1,"parent awake");
        auto choice=std::to_string(count);setenv("OPTICRAFT_CMDFILE","native-fixture",1);setenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT",choice.c_str(),1);
        ck(m.damage_hostile_near(at,1.f,100.f,drops),"owner lethal");const auto saved=snapshot(m);ck(saved.starts_with(W::v24_magic)&&inspect(saved,count,true),"intent saved before publication");
        setenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT",count==4?"2":"4",1);
        Mobs_Update restored;restored.set_hostiles_enabled(true);std::istringstream read(saved);restored.load_wild(read);
        auto far=v;far.position={1000,7,1000};for(int i=0;i<10;++i)restored.update_tick(.05f,far,w,drops);ck(inspect(snapshot(restored),count,true),"distant intent unchanged");
        for(int i=0;i<6;++i)restored.update_tick(.05f,v,w,drops);ck(!inspect(snapshot(restored),count,false),"exact offspring after reopen");
        for(int i=0;i<5;++i)restored.update_tick(.05f,v,w,drops);ck(!inspect(snapshot(restored),count,false),"no duplicate");
        ck(drops.get_items().empty(),"larger parent no generated combat loot");
    }
    unsetenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT");unsetenv("OPTICRAFT_CMDFILE");
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];
    if(mode=="native"){native(root);return 0;}
    ck(argc==4,"case");std::string kind=argv[3];unsigned count=kind=="pending"?3:4;
    if(mode=="verify"||mode=="verify-phase"){
        std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"wild");
        inspect(std::string{std::istreambuf_iterator<char>(in),{}},count,mode=="verify-phase");
        std::ifstream di(root/"dropped_items.txt");Dropped_Item_Manager d;if(di)ck(d.load(di),"drops");ck(d.get_items().empty(),"no slimeballs or XP from big parent");return 0;
    }
    ck(mode=="seed"&&fs::create_directories(root),"fresh");World_Settings s;s.name="Lineage";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);
    World_File f(root/"world.json");ck(f.save(s),"world");World_Generator gen("Classic",s.seed,Dimension_Id::Overworld);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);auto key=gen.get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,0,z,B::Stone);
    if(kind=="parent"){for(auto p:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})for(int y:{1,2})grid.set(12+p.x,y,12+p.y,B::Stone);grid.set(12,6,12,B::Damaged_Anvil);}
    ck(f.save_chunk(0,22,0,key,grid)&&f.flush_chunks(key),"floor");std::ofstream out(root/"wild_mobs.txt");
    if(kind=="parent"){out<<W::v22_magic<<'\n';W::write(out,parent({12.5f,705,12.5f}),22);}
    else{out<<W::v24_magic<<'\n';W::write(out,W::pending_split({12.5f,705,12.5f},2,count,name,true),24);}
    ck(bool(out),"seed");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
