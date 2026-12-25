#include "entities/hostile/Hostile_Mob.h"
#include "entities/hostile/Witch_Potion.h"
#include "mobs/Wild_Mob_Save.h"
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
using B=Block_Types;using namespace std::chrono_literals;namespace W=Wild_Mob_Save;namespace P=Witch_Potion;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void rules(){
    ck(P::choose({true,true,true,false,false,false,12})==P::Kind::Fire,"fire priority");
    ck(P::choose({true,true,true,true,false,false,12})==P::Kind::Water,"water priority");
    ck(P::choose({false,false,true,false,false,false,12})==P::Kind::Healing,"healing before haste");
    ck(P::choose({false,false,true,false,false,false,0})==P::Kind::Speed,"distance");
    ck(P::choose({false,false,true,false,false,true,0})==P::Kind::None,"existing effect");
    P::State s;auto first=s.tick(P::Kind::Healing);ck(first.began==P::Kind::Healing&&first.hold,"start");
    for(unsigned i=1;i<P::drink_ticks;++i){auto r=s.tick(P::Kind::Fire);ck(r.hold&&r.completed==P::Kind::None,"no premature finish or switch");}
    auto end=s.tick(P::Kind::Fire);ck(end.hold&&end.completed==P::Kind::Healing,"selected potion finished");
    for(unsigned i=0;i<P::cooldown_ticks;++i)ck(!s.tick(P::Kind::Fire).hold,"full cooldown");
    ck(s.tick(P::Kind::Fire).began==P::Kind::Fire,"next defensive potion");
}
static void run(Chunk_Manager& w,P::Kind expected,glm::vec3 pos,float hp,glm::vec3 player){
    Hostile_Mob actor(Hostile_Kind::Witch,"Witch",pos,2,false);ck(actor.load_model(),"actual witch model");actor.restore_wild(hp,0);
    Hostile_Context ctx;ctx.player_alive=true;ctx.player_seen=true;ctx.player_position=player;
    auto first=actor.update(.05f,w,ctx);ck(first.drink_started==expected&&actor.drinking_potion()==expected&&!first.throw_potion&&!first.player_damage,"actual selected defense");
    for(unsigned i=1;i<P::drink_ticks;++i){auto r=actor.update(.05f,w,ctx);ck(r.drink_finished==P::Kind::None&&!r.throw_potion&&!r.player_damage&&actor.get_health()==hp,"windup preserved hp and blocks attack");}
    auto finish=actor.update(.05f,w,ctx);ck(finish.drink_finished==expected&&actor.drinking_potion()==P::Kind::None&&!finish.throw_potion,"actual finished potion");
    if(expected==P::Kind::Healing){
        ck(actor.get_health()==hp+P::heal,"healing exact");
        bool attacked=false;for(unsigned i=0;i<65;++i){auto r=actor.update(.05f,w,ctx);attacked|=r.throw_potion;ck(r.drink_started==P::Kind::None,"witch cooldown");}
        ck(attacked,"ordinary attack resumes");
    }else{
        const auto effect=expected==P::Kind::Fire?Status_Effect::Fire_Resistance:expected==P::Kind::Water?Status_Effect::Water_Breathing:Status_Effect::Speed;
        ck(actor.effects().has(effect),"actual status applied");
        Status_Effects restore;ck(restore.deserialize(actor.effects().serialize())&&restore.has(effect),"effect into existing save");
    }
}
int main(int argc,char**argv)try{
    rules();ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argc==2?"native":argv[1];const std::filesystem::path root=argv[argc-1];const bool verify=mode=="verify";
    if(verify){
        std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"saved witch");W::Store store;store.load(in);unsigned count=0;
        store.each([&](const auto&r){if(r.custom_name=="Potion Witch"){ck(r.group==W::Group::Hostile&&r.kind==unsigned(Hostile_Kind::Witch)&&r.hp==14.f,"exact healed witch record");++count;}});
        ck(count==1,"one healed witch");std::cout<<"PASS exact saved healed witch.\n";return 0;
    }
    ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Witch drink";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=10.5f;
    ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="native"){
        b.set(20,1,10,B::Fire);
        for(int x=22;x<=26;++x)for(int z=22;z<=26;++z)for(int y=1;y<=3;++y)b.set(x,y,z,B::Water);
    }
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    if(mode=="seed"){
        W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Witch);r.position={10.5f,705,10.5f};r.hp=10.f;r.custom_name="Potion Witch";
        std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';W::write(out,r);ck(bool(out),"saved actual damaged witch");
        std::cout<<"PASS seeded wounded witch.\n";return 0;
    }
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,705,10.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    run(w,P::Kind::Healing,{10.5f,705,10.5f},10.f,{14.5f,705,10.5f});
    run(w,P::Kind::Fire,{20.5f,705,10.5f},26.f,{16.5f,705,10.5f});
    run(w,P::Kind::Water,{24.5f,705,24.5f},26.f,{20.5f,705,24.5f});
    run(w,P::Kind::Speed,{8.5f,705,20.5f},26.f,{22.5f,705,20.5f});
    Hostile_Mob other(Hostile_Kind::Zombie,"Zombie",{8.5f,705,8.5f},2,false);ck(other.load_model(),"zombie");other.restore_wild(8,0);auto r=other.update(.05f,w,{});ck(r.drink_started==P::Kind::None&&other.get_health()==8,"other species unchanged");
    std::cout<<"PASS production witch healing, heat/water/speed effects, windup, cooldown, resume and other species.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
