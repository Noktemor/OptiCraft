#include "mobs/village/Village_Age.h"
#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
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
#include <map>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{10.5f,705,13.5f};
static constexpr const char* residents="VILLAGE_1 3\nR 1 9.5 705 10.5 0 0 0 0 0 0 0 0 0 179.8 20 100\nR 2 2048.5 705 10.5 0 0 0 0 0 0 0 0 0 179.8 20 100\n";
struct Row{float age,cooldown;};
static std::map<uint64_t,Row> state(const Village_System& v){
    std::map<uint64_t,Row> out;std::istringstream in(v.serialize());std::string line;
    while(std::getline(in,line))if(line.starts_with("R ")){std::istringstream row(line.substr(2));uint64_t id;float x,y,z,hp;Row a;int p,hx,hy,hz,hh,jx,jy,jz,hj;ck(bool(row>>id>>x>>y>>z>>p>>hx>>hy>>hz>>hh>>jx>>jy>>jz>>hj>>a.age>>hp>>a.cooldown),"resident");out[id]=a;}return out;
}
static void rules(){
    float x=0;unsigned ticks=0;
    while(x<Village_Age::adult&&ticks<25000){x=Village_Age::advance(x,.05f);++ticks;}
    ck(ticks==24000&&x==180,"exact 20 minute fixed-tick maturity");
    ck(Village_Age::advance(600,.05f)==600&&Village_Age::advance(20,0)==20,"legacy adult and paused age");
    std::cout<<"PASS full "<<ticks<<" ticks = "<<ticks*.05f<<" seconds of resident growth\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");rules();std::string mode=argv[1];fs::path root=argv[2];World_File file(root/"world.json");
    if(mode=="verify"){
        std::ifstream in(root/"villagers.txt");ck(bool(in),"saved residents");Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));auto s=state(v);ck(s.size()==2&&s.at(1).age>=180&&s.at(1).cooldown<100&&s.at(2).age==179.8f&&s.at(2).cooldown==100,"local maturity and distant frozen state");std::cout<<"PASS actual checkpoint local matured, remote age and cooldown frozen.\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Villager growth";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,0,z,B::Stone);ck(file.save_chunk(0,22,0,key,g)&&file.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"villagers.txt");out<<residents;ck(bool(out),"resident seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0)&&!w.is_chunk_loaded(64,22,0),"resident and absent");
    Village_System v;v.deserialize(residents);Mob_Nav::System nav;
    auto advance=[&](Village_System& owner,unsigned n){for(unsigned i=0;i<n;++i)owner.tick(.05f,player,false,w,nav,{},[](glm::vec3,float,float){return false;});};
    advance(v,20);auto early=state(v);ck(early.at(1).age<180&&early.at(1).age>179.9&&early.at(2).age==179.8f&&early.at(2).cooldown==100,"one second no early growth, remote frozen");
    Village_System restored;restored.deserialize(v.serialize());advance(restored,10);auto late=state(restored);ck(late.at(1).age==180&&late.at(1).cooldown<99&&late.at(2).age==179.8f&&late.at(2).cooldown==100,"reloaded local growth and exact remote");
    std::cout<<"PASS real resident simulation, mid-growth reload and absent resident.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
