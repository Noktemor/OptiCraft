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
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Hostile_Kind;using A=Aquatic::Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{16.5f,7,16.5f},at{10.5f,7,10.5f};
static W::Record record(int species,V p,std::string name,bool baby=false,bool recovered=false){
    W::Record r;r.group=species==0?W::Group::Pig:species==4?W::Group::Horse:species<=3?W::Group::Passive:species<=7?W::Group::Fauna:W::Group::Hostile;
    r.kind=species==1?unsigned(Passive_Kind::Cow):species==2?unsigned(Passive_Kind::Sheep):species==3?unsigned(Passive_Kind::Chicken):
        species==5?unsigned(A::Rabbit):species==6?unsigned(A::Llama):species==7?unsigned(A::Sporeback):species==8?unsigned(K::Zombie):species==9?unsigned(K::Skeleton):0;
    r.tier=species>=8?(baby?1:2):0;r.hp=1;r.position=p;r.custom_name=std::move(name);
    if(baby&&species<8){if(species>=5)r.pet.baby=Pets::grow_ticks;else r.breeding.make_baby();}
    Mob_Equipment gear;if(recovered){Item_Stack h{B::Iron_Helmet,1,3};h.custom_name="Owned helmet";ck(gear.equip_armor_from(h),"armor");}
    if(species>=8)W::capture_equipment(r,gear);
    ck(W::valid(r),"valid row");return r;
}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream i(o.str());W::Store st;st.load(i);std::optional<W::Record> r;st.each([&](const auto& x){if(x.custom_name=="Physical victim")r=x;});return r;}
static std::pair<int,int> loot(const Dropped_Item_Manager& d){
    int generated=0,returned=0;for(const auto& i:d.get_items()){ck(!i.experience,"no uncredited experience");if(i.stack.custom_name=="Owned helmet"){ck(i.stack.type==B::Iron_Helmet&&i.stack.damage==3,"exact gear");returned+=i.stack.count;}else generated+=i.stack.count;}return {generated,returned};
}
static void native(Chunk_Manager& w){
    unsigned cases=0;
    // Blast and anvil use real resident actor dispatch. Low HP forces lethal
    // admission without changing the damage formula or worker cadence.
    for(int species=0;species<10;++species)for(int source=0;source<2;++source)for(int condition=0;condition<3;++condition){
        const bool enabled=condition!=1,baby=condition==2&&species<8,recovered=species>=8&&condition!=0;
        if(condition==2&&species>=8)continue;
        int generated=0;
        for(int trial=0;trial<12;++trial){
            auto r=record(species,at,"Physical victim",baby,recovered);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=enabled;
            for(int n=0;n<4;++n)m.update_tick(.05f,v,w,d);
            auto a=actor(m);ck(bool(a),"resident physical victim");
            const auto cell=glm::ivec3(glm::floor(a->position));
            auto hit=[&]{return source==0?m.damage_by_anvil(cell,1000,d,enabled,&w):m.damage_in_radius(a->position,2,1000,d,false,nullptr,enabled,&w);};
            ck(hit()==1&&!actor(m),"one lethal hit");auto first=loot(d);ck(first.second==int(recovered),"owned gear returned");
            ck(hit()==0&&loot(d)==first,"no repeated outcome");generated+=first.first;++cases;
        }
        ck(enabled&&!baby?generated>0:generated==0,"expected generated drops");std::cout<<"species "<<species<<" source "<<source<<" condition "<<condition<<" generated "<<generated<<'\n';
    }
    for(int species:{4,8,9})for(bool enabled:{false,true}){
        int generated=0;
        for(int trial=0;trial<12;++trial){
            const bool recovered=species>=8;auto r=record(species,at,"Physical victim",false,recovered);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=enabled;
            for(int n=0;n<4;++n)m.update_tick(.05f,v,w,d);auto a=actor(m);ck(bool(a),"conductor");
            Lightning_Attraction::Candidate c{species==4?Lightning_Attraction::Kind::Horse:Lightning_Attraction::Kind::Hostile,0,a->position,0,1};
            ck(m.hit_lightning_conductor(c,d,enabled,&w)==1&&!actor(m),"accepted conductor lethal");auto first=loot(d);ck(first.second==int(recovered),"conductor gear");
            ck(m.hit_lightning_conductor(c,d,enabled,&w)==0&&loot(d)==first,"conductor once");generated+=first.first;++cases;
        }
        ck(enabled?generated>0:generated==0,"conductor loot rule");std::cout<<"conductor "<<species<<" enabled "<<enabled<<" generated "<<generated<<'\n';
    }
    std::cout<<"PASS "<<cases<<" real owner lethal anvil/blast/conductor cases, age/rule/gear/XP and duplicate checks.\n";
}
static std::string name(int n){return "Anvil victim "+std::to_string(n);}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];bool enabled=argc<4||std::string(argv[3])=="on";World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs.txt"),di(root/"dropped_items.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store st;st.load(wi);unsigned alive=0;st.each([&](auto& r){if(r.custom_name.starts_with("Anvil victim"))++alive;});ck(!alive,"all actual named deaths");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");int pork=0,flesh=0,gear=0;for(auto& i:d.get_items()){ck(!i.experience,"zero environmental XP");if(i.stack.type==B::Raw_Porkchop){ck(i.position.z<17.f,"baby did not generate pork");pork+=i.stack.count;}else if(i.stack.type==B::Rotten_Flesh)flesh+=i.stack.count;else if(i.stack.custom_name=="Owned helmet")gear+=i.stack.count;}
        ck((enabled?pork>0&&flesh>0:pork==0&&flesh==0)&&gear==1,"actual age/mobLoot/ownership");std::cout<<"PASS anvil actual rule "<<enabled<<" pork "<<pork<<" flesh "<<flesh<<" helmet "<<gear<<" XP 0\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Physical death loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=mode=="seed"?705.f:7.f;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Loot,enabled);ck(f.save(s),"world");
    Chunk_Block_Grid g;int floor=mode=="seed"?0:6;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,floor,z,B::Stone);
    if(mode=="seed"){for(int n=0;n<16;++n){int x=10+3*(n%4),z=n<4?10:n<8?13:n<12?19:22;
        for(auto q:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})for(int y:{1,2})g.set(x+q.x,y,z+q.y,B::Stone);
        g.set(x,6,z,B::Anvil);
    }}
    ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"grid");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';for(int n=0;n<16;++n)W::write(out,record(n<2?0:n<8?8:0,{10.5f+3*(n%4),705.f,n<4?10.5f:n<8?13.5f:n<12?19.5f:22.5f},name(n),n>=8,n==2));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
