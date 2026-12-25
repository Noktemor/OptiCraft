#include "mobs/Mobs_Update.h"
#include "entities/hostile/Skeleton_Fear.h"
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
using B=Block_Types;using namespace std::chrono_literals;
namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static glm::vec3 position(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store s;s.load(in);std::optional<glm::vec3> p;
    s.each([&](const auto&r){if(r.custom_name=="Archer")p=r.position;});
    ck(p.has_value(),"actual archer persists");return *p;
}
static float scenario(Chunk_Manager& chunks,bool wolf,bool baby,bool blocked){
    const auto at=blocked?glm::vec3(24.5f,705,20.5f):glm::vec3(12.5f,705,12.5f);
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);
    W::Record r;r.group=W::Group::Hostile;r.kind=W::skeleton_kind_id;r.tier=2;r.hp=hostile_stats(Hostile_Kind::Skeleton).max_health;r.position=at;r.custom_name="Archer";
    std::ostringstream seed;seed<<W::magic<<'\n';W::write(seed,r);std::istringstream in(seed.str());mobs.load_wild(in);
    if(wolf){
        Pet_Save::Record p;p.kind=Aquatic::Kind::Wolf;p.position=at-glm::vec3(2,0,0);p.health=Aquatic::get(p.kind).hp;p.state.sitting=true;
        if(baby)p.state.baby=Pets::grow_ticks;
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::write(out,p);std::istringstream pet(out.str());ck(mobs.load_pets(pet),"sitting wolf fixture");
    }
    Mob_Player_View player;player.overworld=true;player.survival=true;player.night=true;player.sky_brightness=0;player.spawn_radius=32;player.position=at-glm::vec3(4,0,0);
    mobs.update_tick(.05f,player,chunks,drops);unsigned live=0;mobs.visit_pressure_bodies([&](auto,float){++live;});ck(live>=(wolf?2u:1u),"actual resident actors");
    float max_x=position(mobs).x;
    for(int i=0;i<20;++i){mobs.update_tick(.05f,player,chunks,drops);max_x=std::max(max_x,position(mobs).x);}
    std::cout<<"OBS wolf="<<wolf<<" baby="<<baby<<" blocked="<<blocked<<" rightward="<<max_x-at.x<<'\n';
    return max_x-at.x;
}
int main(int argc,char**argv)try{
    ck(Skeleton_Fear::near({0,0,0},{5.9f,0,0})&&!Skeleton_Fear::near({0,0,0},{6.f,0,0})&&!Skeleton_Fear::near({0,0,0},{0,3.1f,0}),"radius and vertical gate");
    ck(Skeleton_Fear::escape({2,4,0},{0,0,0})==glm::vec3(1,0,0),"horizontal away");
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Skeleton fear";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y)for(int z=15;z<=26;++z)b.set(23,y,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"resident platform");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(15.5f,705,15.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,22,0)&&chunks.get_block_world(23,705,20)==B::Stone,"wall resident");
    const auto no_wolf=scenario(chunks,false,false,false),adult=scenario(chunks,true,false,false),baby=scenario(chunks,true,true,false),blocked=scenario(chunks,true,false,true);
    ck(adult>.4f&&adult>no_wolf+.3f&&adult>baby+.3f&&adult>blocked+.3f,"adult visible wolf uniquely causes retreat");
    std::cout<<"PASS actual owner archer retreat vs no wolf, puppy and solid occlusion.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
