// Actual compiled mob owner, resident cave fixture and original animated asset.
#include "mobs/Mobs_Update.h"
#include "mobs/Bat_Rules.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <iostream>
namespace fs=std::filesystem;using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static void ready(Chunk_Manager& w,glm::vec3 p){
    auto c=w.get_chunk_coords_for_world(int(p.x),int(p.y),int(p.z));auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){
        w.update_player_position(p.x,p.y,p.z);std::this_thread::sleep_for(5ms);
    }
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident cave");
}
static Wild_Mob_Save::Record find_bat(const Mobs_Update& owner){
    std::ostringstream out;owner.save_wild(out);std::istringstream in(out.str());std::string version,line;
    std::getline(in,version);
    int v=version==Wild_Mob_Save::v9_magic?9:version==Wild_Mob_Save::magic?10:version==Wild_Mob_Save::v11_magic?11:version==Wild_Mob_Save::v12_magic?12:13;
    while(std::getline(in,line)){
        std::istringstream row(line);Wild_Mob_Save::Record r;
        if(Wild_Mob_Save::read(row,r,v)&&r.group==Wild_Mob_Save::Group::Fauna&&r.kind==unsigned(Aquatic::Kind::Bat))return r;
    }
    throw std::runtime_error("bat missing in saved wild records");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Mob model;ck(model.load("assets/mobs/bat.glb")&&model.has_skeleton()&&model.has_animation("Fly")&&model.has_animation("Hang"),"actual animated model");
    model.play_animation("Fly",true);model.update(.07f);ck(model.get_current_animation()=="Fly","fly clip");
    model.play_animation("Hang",true);model.update(.2f);ck(model.get_current_animation()=="Hang","hang clip");
    fs::path path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"world settings");
    auto generator=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    generator->set_generation_algorithm(9);generator->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(generator);w.set_world_storage(f,generator->get_storage_key());w.set_vertical_radius(2);
    ready(w,{16,45,16});
    for(int x=4;x<=25;++x)for(int z=4;z<=25;++z)for(int y=44;y<=48;++y){
        const B b=(y==48||y==44)?B::Stone:B::Air;
        if(w.get_block_world(x,y,z)!=b)ck(w.set_block_world(x,y,z,b),"carve fixture cave");
    }
    Wild_Mob_Save::Record bat;bat.group=Wild_Mob_Save::Group::Fauna;bat.kind=unsigned(Aquatic::Kind::Bat);
    bat.position={8.5f,Bat_Rules::hang_y(48),8.5f};bat.hp=6;
    std::ostringstream saved;saved<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(saved,bat);
    Mobs_Update owner;std::istringstream in(saved.str());owner.load_wild(in);
    Mob_Player_View player;player.position={20.5f,45,20.5f};player.difficulty=0;player.survival=false;player.overworld=true;
    Dropped_Item_Manager drops;
    for(int i=0;i<12;++i)owner.update_tick(.05f,player,w,drops);
    auto hanging=find_bat(owner);
    ck(glm::distance(hanging.position,bat.position)<.03f,"restored roost holds actual position");
    player.position={8.5f,45,11.f};
    for(int i=0;i<30;++i)owner.update_tick(.05f,player,w,drops);
    auto flying=find_bat(owner);
    ck(glm::distance(flying.position,hanging.position)>.2f,"player proximity wakes bat");
    ck(owner.summon_aquatic(Aquatic::Kind::Bat,1,{16,45,16},w)==1,"manual spawn finds actual resident air");
    ck(Mobs_Update::is_spawn_egg(B::Bat_Spawn_Egg),"bat egg registered");
    ck(owner.spawn_from_egg(B::Bat_Spawn_Egg,{20.5f,45.1f,20.5f},w),"bat egg actual resident air");
    ck(!owner.spawn_from_egg(B::Bat_Spawn_Egg,{20.5f,48.1f,20.5f},w),"bat egg refuses solid ceiling");
    ck(drops.get_items().empty(),"ambient bat produced no loot");
    std::cout<<"PASS original skin and Fly/Hang clips; real saved bat restoration, ceiling roost, player approach wakes it, summon in resident air\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
