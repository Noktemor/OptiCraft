#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Aquatic::Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{16.5f,705,16.5f};
static void rules(){
    Breeding_State ordinary;ordinary.make_baby();Pets::State pet;pet.baby=Pets::grow_ticks;
    ck(ordinary.grow_left==1200&&pet.baby==24000&&ordinary.size_factor()==.5f,"20 minute newborns");
    for(int i=0;i<23999;++i){ordinary.update(.05f);pet.tick();ck(ordinary.is_baby()&&pet.baby,"not mature early");}
    ck(ordinary.grow_left==.05f&&pet.baby==1,"one fixed tick remains");
    ordinary.update(.05f);pet.tick();ck(!ordinary.is_baby()&&!pet.baby&&ordinary.size_factor()==1.f,"exact adult tick");
    ordinary.start_love();ordinary.finish_breeding();for(int i=0;i<5999;++i)ordinary.update(.05f);
    ck(ordinary.cooldown_left==.05f&&!ordinary.can_be_fed(),"exact cooldown");ordinary.update(.05f);ck(ordinary.can_be_fed(),"adult cooldown complete");
    std::cout<<"PASS 24000 ticks for both age owners and 6000 tick cooldown\n";
}
static W::Record ground(W::Group g,const char* name,V where,float age,unsigned k=0){
    W::Record r;r.group=g;r.kind=k;r.position=where;r.hp=g==W::Group::Horse?20:10;r.breeding.grow_left=age;r.custom_name=name;return r;
}
static W::Record rabbit(const char* name,V where,unsigned ticks){W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Rabbit);r.position=where;r.hp=5;r.custom_name=name;r.pet.baby=ticks;return r;}
static Pet_Save::Record wolf(const char* name,V where,unsigned ticks,bool sitting){Pet_Save::Record r;r.kind=K::Wolf;r.position=where;r.health=Aquatic::get(K::Wolf).hp;r.state.tamed=true;r.state.sitting=sitting;r.state.baby=ticks;r.custom_name=name;return r;}
static void wild_rows(std::ostream& o){
    o<<W::magic<<'\n';for(auto r:{
        ground(W::Group::Pig,"New pig",{8.5f,705,8.5f},1200),
        ground(W::Group::Passive,"Near cow",{13.5f,705,8.5f},.15f),
        ground(W::Group::Horse,"Near horse",{19.5f,705,8.5f},1.f),
        rabbit("Near rabbit",{24.5f,705,8.5f},3),
        ground(W::Group::Pig,"Far pig",{2048.5f,705,8.5f},1200)})
        {ck(W::valid(r),"valid wild record");W::write(o,r);}
}
static void pet_rows(std::ostream& o){o<<Pet_Save::magic<<'\n';Pet_Save::write(o,wolf("Near wolf",{25.5f,705,16.5f},3,true));Pet_Save::write(o,wolf("Far wolf",{2048.5f,705,16.5f},24000,true));}
static std::map<std::string,W::Record> wild(std::istream& in){W::Store store;store.load(in);std::map<std::string,W::Record> out;store.each([&](const auto& r){out[r.custom_name]=r;});return out;}
static std::map<std::string,W::Record> wild(const Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());return wild(in);}
static std::map<std::string,Pet_Save::Record> pets(std::istream& in){
    std::string line;ck(bool(std::getline(in,line))&&line==Pet_Save::magic,"pet magic");std::map<std::string,Pet_Save::Record> out;
    while(std::getline(in,line)){std::istringstream row(line);Pet_Save::Record r;ck(Pet_Save::read(row,r),"pet record");out[r.custom_name]=r;}return out;
}
static std::map<std::string,Pet_Save::Record> pets(const Mobs_Update& m){std::ostringstream o;m.save_pets(o);std::istringstream in(o.str());return pets(in);}
static void final_check(const std::map<std::string,W::Record>& w,const std::map<std::string,Pet_Save::Record>& p){
    ck(w.at("New pig").breeding.grow_left<1200&&w.at("New pig").breeding.grow_left>1150,"newborn active timer persists");
    ck(!w.at("Near cow").breeding.is_baby()&&!w.at("Near horse").breeding.is_baby()&&!w.at("Near rabbit").pet.baby,"resident near-threshold matured");
    ck(w.at("Far pig").breeding.grow_left==1200&&p.at("Far wolf").state.baby==24000&&!p.at("Near wolf").state.baby,"remote records unchanged and resident pet adult");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");rules();std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    if(mode=="verify"){std::ifstream wi(root/"wild_mobs.txt"),pi(root/"pets.txt");ck(bool(wi)&&bool(pi),"saved owners");final_check(wild(wi),pets(pi));std::cout<<"PASS actual checkpoint, resident and sleeping children\n";return 0;}
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Animal growth";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,0,z,B::Stone);ck(f.save_chunk(0,22,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream wi(root/"wild_mobs.txt"),pi(root/"pets.txt");wild_rows(wi);pet_rows(pi);ck(bool(wi)&&bool(pi),"seed owners");return 0;}
    Chunk_Manager chunks(1,false);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_world_generator(gen);chunks.set_world_storage(f,key);chunks.set_vertical_radius(1);
    for(int i=0;i<2000&&!chunks.is_chunk_loaded(0,22,0);++i){chunks.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(chunks.is_chunk_loaded(0,22,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;m.set_hostiles_enabled(false);
    std::ostringstream w,p;wild_rows(w);pet_rows(p);std::istringstream wi(w.str()),pi(p.str());m.load_wild(wi);ck(m.load_pets(pi),"pets restored");
    Mob_Player_View view;view.position=player;view.alive=false;view.natural_spawning=false;view.spawn_radius=32;
    float before=1.f;
    for(int n=0;n<12&&before==1.f;++n){m.update_tick(.05f,view,chunks,drops);before=wild(m).at("Near horse").breeding.grow_left;}
    ck(before==.95f,"horse consumed one actual simulation tick");
    for(int n=0;n<20;++n)m.update_frame(.016f,view,[](V){return false;},chunks,&drops);
    ck(wild(m).at("Near horse").breeding.grow_left==before,"no frame-age double advancement");
    for(int n=0;n<40;++n)m.update_tick(.05f,view,chunks,drops);
    final_check(wild(m),pets(m));std::cout<<"PASS exact fixed horse tick, frame independence, mixed save and dormant controls\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
