#include "physics/Mob_Fall_World.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Pig.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/hostile/Hostile_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
template<class Mob,class Step>
static void drop(Mob& mob,Step step,int expected){
    float prev=mob.get_position().y;bool falling=false;const int hp=int(mob.get_health());
    for(int i=0;i<180;++i){step();const float now=mob.get_position().y;
        if(now<prev-.01f)falling=true;
        if(falling&&now>prev+.01f){
            const int damage=hp-int(mob.get_health());
            std::cout<<"mob first bounce feet="<<prev<<" rise="<<now-prev<<" damage="<<damage<<"\n";
            ck(prev>=7.562f&&prev<=7.70f,"actual bed mattress/pillow height");
            ck(damage==expected,"exact half landing damage");return;
        }
        prev=now;
    }
    throw std::runtime_error("no rebound");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);Chunk_Block_Grid c;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)c.set(x,6,z,B::Stone);
    const B bed=static_cast<B>(420);ck(Bed_Mechanics::is_bed(bed),"registry");
    for(int z=4;z<28;++z)for(int x=8;x<16;++x){
        c.set(x,7,z,bed);c.set_meta(x,7,z,Block_Meta::facing_east|((x&1)?Bed_Mechanics::kHead:0));
    }
    c.set(16,7,16,B::Stone);c.set(12,9,22,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"section");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(10,10,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    auto hit=Mob_Fall::world_contact(w,{12.5f,12.f,10.5f},6.9f,.4f,[&](float y){return Mob_Fall::clear_body(w,{12.5f,y,10.5f},.4f,1.4f);});
    ck(hit&&hit->support==Mob_Fall::Support::Bed&&std::abs(hit->surface-7.5625f)<.001f,"swept mattress wins above floor");
    hit=Mob_Fall::world_contact(w,{12.5f,12.f,22.5f},6.9f,.4f,[&](float y){return Mob_Fall::clear_body(w,{12.5f,y,22.5f},.4f,1.4f);});
    ck(hit&&hit->support==Mob_Fall::Support::Solid&&hit->surface==10.f,"buried bed not selected");
    Passive_Animal cow(Passive_Kind::Cow,"Bed cow",{12.5f,17.f,8.5f});drop(cow,[&]{cow.update(.05f,w);},6);
    Pig pig("Bed pig",{12.5f,17.f,12.5f});drop(pig,[&]{pig.update(.05f,w);},6);
    Horse horse("Bed horse",{12.5f,17.f,16.5f});Horse_Context hc;hc.player_alive=false;hc.caravan_active=true;drop(horse,[&]{horse.update(.05f,w,hc,{});},6);
    Hostile_Context ctx;ctx.player_alive=false;ctx.player_targetable=false;
    Hostile_Mob zombie(Hostile_Kind::Zombie,"Bed zombie",{12.5f,17.f,18.5f},2,false);drop(zombie,[&]{zombie.update(.05f,w,ctx);},6);
    Hostile_Mob spider(Hostile_Kind::Spider,"Bed spider",{12.5f,17.f,26.5f},2,false);drop(spider,[&]{spider.update(.05f,w,ctx);},6);
    std::cout<<"PASS common animal, mount, hostile bed contacts\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
