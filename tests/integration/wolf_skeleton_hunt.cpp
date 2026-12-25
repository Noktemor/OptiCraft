#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Pet_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using K=Aquatic::Kind;using B=Block_Types;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int y=705,cy=22;
enum S {Normal,Rime,Baby,WrongHunter,WrongPrey,Wall,Sitting,Chase};
static void records(std::ostream& out,S scenario){
    W::Record h;h.group=W::Group::Hostile;h.kind=unsigned(scenario==Rime?Hostile_Kind::RimeArcher:scenario==WrongPrey?Hostile_Kind::Zombie:Hostile_Kind::Skeleton);h.hp=2;h.tier=2;
    h.custom_name="Archer hunt target";h.position=scenario==Wall?glm::vec3(24.7f,y,20.5f):scenario==Chase?glm::vec3(11.4f,y,9.5f):glm::vec3(10.2f,y,9.5f);
    Item_Stack helmet{B::Iron_Helmet,1};helmet.damage=3;helmet.custom_name="Recovered archer helmet";Mob_Equipment gear;ck(gear.equip_armor_from(helmet),"recoverable gear");
    if(scenario!=Rime)W::capture_equipment(h,gear);W::write(out,h);
    if(scenario==Sitting)return;
    W::Record w;w.group=W::Group::Fauna;w.kind=unsigned(scenario==WrongHunter?K::Ocelot:K::Wolf);w.hp=Aquatic::get(K(w.kind)).hp;w.custom_name="Hunter";
    w.position=scenario==Wall?glm::vec3(22.3f,y,20.5f):glm::vec3(9.f,y,9.5f);
    if(scenario==Baby)w.pet.baby=Pets::grow_ticks;W::write(out,w);
}
static std::optional<W::Record> target(std::istream& in){
    W::Store s;s.load(in);std::optional<W::Record> out;
    s.each([&](const auto&r){if(r.custom_name=="Archer hunt target")out=r;});return out;
}
static std::optional<W::Record> target(Mobs_Update& m){std::stringstream s;m.save_wild(s);return target(s);}
static unsigned loot(const Dropped_Item_Manager& d){
    unsigned helmet=0;
    for(const auto& item:d.get_items()){
        ck(item.experience==0,"wild kills grant no XP");
        if(item.stack.custom_name=="Recovered archer helmet"){
            ck(item.stack.type==B::Iron_Helmet&&item.stack.damage==3,"recoverable exact gear");helmet+=item.stack.count;
        }
    }return helmet;
}
static void scenario(Chunk_Manager& chunks,S s){
    Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
    std::stringstream seed;seed<<W::magic<<'\n';records(seed,s);mobs.load_wild(seed);
    if(s==Sitting){
        Pet_Save::Record pet;pet.kind=K::Wolf;pet.position={9,y,9.5f};pet.health=Aquatic::get(K::Wolf).hp;pet.state.tamed=true;pet.state.sitting=true;
        std::stringstream pets;pets<<Pet_Save::magic<<'\n';Pet_Save::write(pets,pet);ck(mobs.load_pets(pets),"sitting tame wolf");
    }
    Mob_Player_View p;p.position={16.5f,y,15.5f};p.overworld=true;p.survival=true;p.night=true;p.sky_brightness=0;p.spawn_radius=32;p.difficulty=0;
    const bool expected=s==Normal||s==Rime||s==Chase;
    const unsigned total=s==Chase?240:60;unsigned tick=0;
    for(;tick<total;++tick){mobs.update_tick(.05f,p,chunks,drops);if(expected&&!target(mobs))break;}
    const auto t=target(mobs);
    if(expected){
        ck(!t&&loot(drops)==(s==Rime?0u:1u),"archer killed, recoverable item only if equipped");
        for(int n=0;n<20;++n)mobs.update_tick(.05f,p,chunks,drops);
        ck(loot(drops)==(s==Rime?0u:1u),"no second death publication");
    }else ck(t&&t->hp==2.f&&loot(drops)==0,"excluded prey remains intact");
    std::cout<<"PASS scenario "<<unsigned(s)<<" "<<(expected?"wild kill":"no kill")<<" ticks "<<tick<<"\n";
}
int main(int argc,char** argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];const std::string mode=argc==2?"native":argv[2];
    if(mode=="verify"){
        std::ifstream in(root/"wild_mobs.txt"),drop(root/"dropped_items.txt");ck(bool(in)&&bool(drop),"saved owners");
        ck(!target(in),"live archer died");Dropped_Item_Manager d;ck(d.load(drop)&&loot(d)==1,"saved single exact recovery without XP");
        std::cout<<"PASS durable wild archer kill, named helmet once, zero XP.\n";return 0;
    }
    ck(mode=="native"||mode=="seed","mode");ck(std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Wolf archer hunt";s.seed=31337;s.dimension="overworld";s.game_mode="creative";s.generation_algorithm=9;s.hydrology_revision=2;s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=18.5f;s.day_time=.75f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0)for(int z=0;z<32;++z)for(int h=1;h<=3;++h)b.set(23,h,z,B::Stone);
        ck(f.save_chunk(cx,cy,cz,key,b),"platform");
    }ck(f.flush_chunks(key),"platform saved");
    if(mode=="seed"){
        std::ofstream seed(root/"wild_mobs.txt");seed<<W::magic<<'\n';records(seed,Normal);
        ck(bool(seed),"seed actual normal prey");return 0;
    }
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,cy,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(16.5f,y,15.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,cy,0),"resident");
    for(S s:{Normal,Rime,Baby,WrongHunter,WrongPrey,Wall,Sitting,Chase})scenario(w,s);
    std::cout<<"PASS wild wolf hunts skeleton/rime archer, excludes other species, babies, tame sitting, walls; exact one recovery and no XP.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
