// Real chunk residency and entity physics, independent of graphics hardware.
#include "physics/Mob_Web_Contact.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Pig.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/hostile/Hostile_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;
using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
template<class Mob,class Step>
static void descent(Mob& mob,Step step,bool immune){
    const auto hp=mob.get_health();
    for(int i=0;i<40;++i)step();
    const auto y=mob.get_position().y;
    std::cout<<"after two seconds y="<<y<<" hp="<<mob.get_health()<<" initial="<<hp<<'\n';
    if(immune){ck(y<6.1f&&mob.get_health()<hp,"spider falls through web normally");return;}
    ck(y>7.f&&y<9.1f&&mob.get_health()==hp,"web arrests falling entity");
    for(int i=0;i<150;++i)step();
    ck(mob.get_position().y<6.1f&&mob.get_health()==hp,"safe final landing after web");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh fixture");
    World_File file(root/"world.json");World_Settings s;s.name="Mob webs";s.seed=12345;s.generation_algorithm=9;ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid blocks;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        blocks.set(x,5,z,B::Stone);
        if(x>=2&&x<=28&&z>=2&&z<=28)for(int y=6;y<=8;++y)blocks.set(x,y,z,Web_Contact::block);
    }
    blocks.set(1,9,1,B::Stone);blocks.set(1,7,1,Web_Contact::block);
    // Four closed wells prevent random walking from leaving the web fixture.
    for(int x:{5,11,17,23,27})for(int y=6;y<19;++y)for(auto d:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})blocks.set(x+d.x,y,12+d.y,B::Stone);
    ck(file.save_chunk(0,0,0,g->get_storage_key(),blocks)&&file.flush_chunks(g->get_storage_key()),"saved resident grid");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,10.f,12.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,0,0)&&w.get_block_world(5,8,12)==Web_Contact::block,"resident web");
    ck(Mob_Web_Contact::horizontal_factor(w,{5.5f,7.f,12.5f},1.4f)==.25f,"horizontal contact factor");
    ck(Mob_Web_Contact::horizontal_factor(w,{5.5f,10.f,12.5f},1.4f)==1.f,"outside web no drag");
    Mob_Fall::State fall;fall.observe(20.f);float v=-30.f;
    auto delta=Mob_Web_Contact::vertical_delta(w,{5.5f,11.f,12.5f},1.4f,.15f,v,fall);
    ck(std::abs(delta+2.03f)<.001f&&v==-.65f&&!fall.peak,"swept web interception");
    fall.observe(20.f);v=-30.f;
    delta=Mob_Web_Contact::vertical_delta(w,{1.5f,11.f,1.5f},1.4f,.15f,v,fall);
    ck(delta==-4.5f&&v==-30.f&&fall.peak,"buried web cannot cancel stone impact");
    Passive_Animal drag_web(Passive_Kind::Cow,"Web drag",{5.5f,6.05f,16.5f});
    Passive_Animal drag_dry(Passive_Kind::Cow,"Dry drag",{1.5f,6.05f,16.5f});
    drag_web.fishing_pull({0,0,4});drag_dry.fishing_pull({0,0,4});
    drag_web.update(.05f,w);drag_dry.update(.05f,w);
    const float slow=drag_web.get_position().z-16.5f,normal=drag_dry.get_position().z-16.5f;
    std::cout<<"horizontal ordinary cow "<<slow<<" vs "<<normal<<'\n';
    ck(normal>.19f&&std::abs(slow-normal*.25f)<.001f,"real movement quarter speed");
    Passive_Animal cow(Passive_Kind::Cow,"Web cow",{5.5f,14.f,12.5f});
    descent(cow,[&]{cow.update(.05f,w);},false);
    Pig pig("Web pig",{11.5f,14.f,12.5f});
    descent(pig,[&]{pig.update(.05f,w);},false);
    Horse horse("Web horse",{17.5f,14.f,12.5f});Horse_Context hc;hc.player_alive=false;hc.caravan_active=true;
    descent(horse,[&]{horse.update(.05f,w,hc,{});},false);
    Hostile_Context ctx;ctx.player_alive=false;ctx.player_targetable=false;
    Hostile_Mob zombie(Hostile_Kind::Zombie,"Web zombie",{23.5f,14.f,12.5f},2,false);
    descent(zombie,[&]{zombie.update(.05f,w,ctx);},false);
    Hostile_Mob spider(Hostile_Kind::Spider,"Web spider",{27.5f,12.f,12.5f},2,false);
    descent(spider,[&]{spider.update(.05f,w,ctx);},true);
    std::cout<<"PASS all native web cases\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
