#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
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
using B=Block_Types;
namespace W=Wild_Mob_Save;
using namespace std::chrono_literals;
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static auto saved(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);ck(bool(out),"saved wild");
    std::istringstream in(out.str());W::Store store;store.load(in);
    std::map<std::string,W::Record> records;
    store.each([&](const auto& r){records[r.custom_name]=r;});return records;
}
static void load(Mobs_Update& m,std::initializer_list<W::Record> records){
    std::ostringstream out;out<<W::magic<<'\n';for(auto& r:records)W::write(out,r);
    std::istringstream in(out.str());m.load_wild(in);
}
static W::Record make(W::Group group,unsigned kind,float hp,const char* name,glm::vec3 pos){
    W::Record r;r.group=group;r.kind=kind;r.tier=2;r.hp=hp;r.position=pos;r.custom_name=name;return r;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"new fixture");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    World_File file(path/"world.json");ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    // Separate swimming basin and dry platform in the same exact section.
    for(int x=2;x<=14;++x)for(int z=2;z<=26;++z)for(int y=1;y<=5;++y)b.set(x,y,z,B::Water);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform and water");
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,705,16.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    using K=Aquatic::Kind;
    const std::array kinds{K::Rabbit,K::Wolf,K::Ocelot,K::Dog,K::Cat,K::Bat,K::CrestedWhistler,K::Fish,K::Squid,K::Dolphin,K::Turtle,K::Axolotl};
    std::vector<W::Record> records;
    for(const auto kind:kinds){
        auto stats=Aquatic::get(kind);
        auto pos=stats.habitat==Aquatic::Habitat::Water?glm::vec3(8.5f,706,11.5f):
            glm::vec3(21.5f,stats.habitat==Aquatic::Habitat::Land?705.f:706.5f,11.5f);
        records.push_back(make(W::Group::Fauna,unsigned(kind),stats.hp,"hook",pos));
    }
    unsigned tested=0;
    for(auto& record:records){
        Mobs_Update m;Dropped_Item_Manager drops;m.set_hostiles_enabled(true);load(m,{record});
        const auto stats=Aquatic::get(Aquatic::Kind(record.kind));
        const bool water=stats.habitat==Aquatic::Habitat::Water;
        Mob_Player_View player;player.position=record.position+glm::vec3(0,0,8);player.overworld=true;player.survival=false;player.spawn_radius=32.f;
        std::optional<Fishing_Item_Hook::Contact> hit;glm::vec3 eye;
        for(int i=0;i<20&&!hit;++i){
            m.update_tick(.05f,player,w,drops);
            auto r=saved(m).at("hook");eye=r.position+glm::vec3(0,stats.height*.5f,5);
            hit=m.trace_fishing_living(eye,{0,0,-6},1,w);
        }
        ck(hit&&hit->living&&hit->id,"actual living contact");
        const auto id=hit->id;
        auto center=m.hooked_living_center(id,eye,32,w);ck(center.has_value(),"stable living ID");
        ck(!m.hooked_living_center(id,eye+glm::vec3(0,0,100),32,w)&&!m.reel_fishing_living(id,eye+glm::vec3(0,0,100),32,w),"range rejects pull");
        const auto wall=glm::ivec3(glm::floor((eye+*center)*.5f));
        ck(w.set_block_world(wall.x,wall.y,wall.z,B::Stone,0),"wall");
        ck(!m.hooked_living_center(id,eye,32,w)&&!m.reel_fishing_living(id,eye,32,w)&&
           !m.trace_fishing_living(eye,{0,0,-6},1,w),"wall rejects contact and pull");
        ck(w.set_block_world(wall.x,wall.y,wall.z,water?B::Water:B::Air,0),"wall removed");
        const auto before=saved(m).at("hook");
        ck(m.reel_fishing_living(id,eye,32,w),"reel real actor");
        for(int i=0;i<7;++i){m.update_tick(.05f,player,w,drops);m.update_frame(.05f,player,[](auto){return false;},w,&drops);}
        const auto after=saved(m).at("hook");
        ck(after.position.z>before.position.z+.10f,"physical approach from pull");
        ck(after.hp==before.hp,"no fishing damage");
        if(water){
            ck(Aquatic::fits(after.position,stats,[&](int x,int y,int z){return w.get_block_world(x,y,z)==B::Water;}),"entire swimmer stays inside water");
        }else if(stats.habitat==Aquatic::Habitat::Land)ck(std::abs(after.position.y-705.f)<.01f,"land support retained");
        m.clear();ck(!m.hooked_living_center(id,eye,32,w)&&!m.reel_fishing_living(id,eye,32,w),"old ID invalid after owner clear");
        ++tested;
        std::cout<<"PASS group "<<unsigned(record.group)<<" kind "<<record.kind<<" pull "<<(after.position.z-before.position.z)<<" HP "<<after.hp<<"\n";
    }
    ck(tested==12,"twelve fauna species");
    std::cout<<"PASS twelve real fauna species, stable IDs, wall/range rejection, support, water and no damage.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
