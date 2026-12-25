#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Predation.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Pet_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
using B=Block_Types;using K=Aquatic::Kind;using P=Passive_Kind;
using namespace std::chrono_literals;
namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record fauna(K kind,glm::vec3 p,float hp,const char* name){
    W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kind);r.position=p;r.hp=hp;r.custom_name=name;return r;
}
static W::Record land(P kind,glm::vec3 p,float hp,const char* name){
    W::Record r;r.group=W::Group::Passive;r.kind=unsigned(kind);r.position=p;r.hp=hp;r.custom_name=name;return r;
}
static auto animals(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);ck(bool(out),"saved wild");
    std::istringstream in(out.str());W::Store s;s.load(in);
    std::map<std::string,W::Record> out_records;
    s.each([&](const auto&r){out_records[r.custom_name]=r;});
    return out_records;
}
static int items(Dropped_Item_Manager& d,B kind){
    int count=0;for(const auto& i:d.get_items())if(i.stack.type==kind)count+=i.stack.count;return count;
}
static void no_xp(Dropped_Item_Manager& d){for(const auto& i:d.get_items())ck(i.experience==0,"wild kills do not grant player XP");}
enum class Scenario{Sheep,Chicken,Rabbit,WrongWolf,WrongCat,BabyWolf,TamedWolf,Blocked,BabySheep,Chase};
static void exercise(Chunk_Manager& chunks,Scenario scenario){
    const bool wolf=scenario!=Scenario::Chicken&&scenario!=Scenario::WrongCat;
    const auto kind=wolf?K::Wolf:K::Ocelot;
    const bool rabbit=scenario==Scenario::Rabbit;
    const bool chicken=scenario==Scenario::Chicken||scenario==Scenario::WrongWolf;
    const bool blocked=scenario==Scenario::Blocked;
    const bool tamed=scenario==Scenario::TamedWolf;
    const bool expect=scenario==Scenario::Sheep||scenario==Scenario::Chicken||rabbit||scenario==Scenario::BabySheep||scenario==Scenario::Chase;
    const auto p=blocked?glm::vec3(22.5f,705,24.5f):(scenario==Scenario::Chase?glm::vec3(7.8f,705,9.5f):glm::vec3(9.0f,705,9.5f));
    const auto q=blocked?glm::vec3(25.6f,705,24.5f):(scenario==Scenario::Chase?glm::vec3(11.5f,705,9.5f):glm::vec3(10.2f,705,9.5f));
    Mobs_Update mobs;Dropped_Item_Manager drops;
    std::ostringstream seed;seed<<W::magic<<'\n';
    auto predator=fauna(kind,p,Aquatic::get(kind).hp,"Hunter");
    if(scenario==Scenario::BabyWolf)predator.pet.baby=Pets::grow_ticks;
    if(!tamed)W::write(seed,predator);
    auto prey=rabbit?fauna(K::Rabbit,q,2.f,"Prey"):land(chicken?P::Chicken:P::Sheep,q,2.f,"Prey");
    if(scenario==Scenario::BabySheep)prey.breeding.make_baby();
    W::write(seed,prey);std::istringstream in(seed.str());mobs.load_wild(in);
    if(tamed){
        Pet_Save::Record r;r.kind=K::Wolf;r.position=p;r.health=Aquatic::get(K::Wolf).hp;r.state.tamed=true;r.state.sitting=false;r.custom_name="Hunter";
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::write(out,r);std::istringstream pet(out.str());ck(mobs.load_pets(pet),"ordinary tamed wolf owner");
    }
    ck(animals(mobs).contains("Prey"),"prey record admitted before simulation");
    Mob_Player_View player;player.position={15.5f,705,15.5f};player.overworld=true;player.survival=true;player.spawn_radius=32.f;
    // Real simulation tick, not a direct call to the predation helper.
    bool woke=false,dead=false,moved=false;unsigned ticks=0;
    for(;ticks<240;++ticks){
        mobs.update_tick(.05f,player,chunks,drops);
        if(ticks%4==0){
            const auto saved=animals(mobs);
            ck(tamed||saved.contains("Hunter"),"saved hunter retained");
            unsigned active=0;mobs.visit_pressure_bodies([&](glm::vec3,float){++active;});
            woke|=active>=2;
            if(saved.contains("Hunter")&&glm::distance(saved.at("Hunter").position,p)>.8f)moved=true;
            if(!saved.contains("Prey")){dead=true;woke|=active>=1;break;}
            if(!expect)ck(saved.at("Prey").hp==2.f,"non-target not damaged");
        }
        if(!expect&&ticks>=95)break;
    }
    ck(woke&&dead==expect,"actual expected predator outcome");
    if(scenario==Scenario::Chase)ck(moved,"actual pursuit before bite from outside contact");
    const auto initial=animals(mobs);
    if(expect)ck(!initial.contains("Prey")&&initial.contains("Hunter"),"prey died, hunter survives");
    else ck(initial.contains("Prey")&&initial.at("Prey").hp==2.f,"control prey alive");
    no_xp(drops);
    const auto qty=[&](){int n=0;for(const auto& d:drops.get_items()){n+=d.stack.count;}return n;};
    const int before=qty();
    if(expect){
        if(scenario==Scenario::Sheep||scenario==Scenario::Chase)ck(items(drops,B::White_Wool)==1&&items(drops,B::Raw_Mutton)>=1&&items(drops,B::Raw_Mutton)<=2,"adult sheep loot");
        if(scenario==Scenario::Chicken)ck(items(drops,B::Raw_Chicken)==1&&items(drops,B::Feather)<=2,"adult chicken loot");
        if(rabbit)ck(items(drops,B::Raw_Rabbit)<=1&&items(drops,B::Rabbit_Hide)<=1&&items(drops,B::Rabbit_Foot)==0,"wild rabbit loot no rare player reward");
        if(scenario==Scenario::BabySheep)ck(before==0,"baby no loot");
        for(int i=0;i<30;++i)mobs.update_tick(.05f,player,chunks,drops);
        ck(qty()==before,"no duplicate prey loot");
    }else ck(before==0,"control no loot");
    std::cout<<"PASS actual "<<unsigned(scenario)<<" "<<(expect?"natural hunt and loot":"excluded/obstructed prey intact")<<" after "<<ticks<<" ticks.\n";
}
int main(int argc,char**argv)try{
    using namespace Wild_Predation;
    ck(predator(K::Wolf,false,false)&&predator(K::Ocelot,false,false)&&!predator(K::Wolf,true,false)&&!predator(K::Wolf,false,true)&&!predator(K::Dog,false,false),"species and adult wild gate");
    ck(hunts(K::Wolf,P::Sheep)&&hunts(K::Wolf,K::Rabbit)&&hunts(K::Ocelot,P::Chicken)&&!hunts(K::Ocelot,P::Sheep)&&!hunts(K::Wolf,P::Chicken),"exact diet");
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Wild predation";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y){
        for(int a=6;a<=13;++a){b.set(6,y,a,B::Stone);b.set(13,y,a,B::Stone);b.set(a,y,6,B::Stone);b.set(a,y,13,B::Stone);}
        for(int a=20;a<=29;++a){b.set(20,y,a,B::Stone);b.set(29,y,a,B::Stone);b.set(a,y,20,B::Stone);b.set(a,y,29,B::Stone);b.set(24,y,a,B::Stone);}
    }
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"resident pens");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(15.5f,705,15.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,22,0)&&chunks.get_block_world(24,705,24)==B::Stone,"walls resident");
    for(auto scenario:{Scenario::Sheep,Scenario::Chicken,Scenario::Rabbit,Scenario::WrongWolf,Scenario::WrongCat,Scenario::BabyWolf,Scenario::TamedWolf,Scenario::Blocked,Scenario::BabySheep,Scenario::Chase})exercise(chunks,scenario);
    std::cout<<"PASS ten production animal-owner cases.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
