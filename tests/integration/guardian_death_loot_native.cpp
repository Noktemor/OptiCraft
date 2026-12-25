// Production-linked owner and dropped-item checkpoint fixture.
#include "mobs/village/Village_System.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;
using B=Block_Types;
using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static void ready(Chunk_Manager& w,glm::vec3 p){
    const auto c=w.get_chunk_coords_for_world(int(p.x),int(p.y),int(p.z));
    const auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){
        w.update_player_position(p.x,p.y,p.z);std::this_thread::sleep_for(5ms);
    }
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident body chunk");
}
static void aim(Village_System& owner,float x){
    for(float h:{1.4f,1.1f,.7f,2.f})
        if(owner.aim({x,240.f+h,11.f},{0.f,0.f,-1.f},5.f)>=0.f)return;
    throw std::runtime_error("guardian ray missing");
}
static Guardian_Death_Loot::Rewards items(const Dropped_Item_Manager& drops){
    Guardian_Death_Loot::Rewards r;
    for(const auto& d:drops.get_items()){
        switch(d.stack.type){
        case B::Iron_Ingot:r.iron+=d.stack.count;break;
        case B::Flower:r.flowers+=d.stack.count;break;
        case B::Snowball:r.snowballs+=d.stack.count;break;
        default:throw std::runtime_error("unexpected guardian reward");
        }
    }
    return r;
}
static void same(Guardian_Death_Loot::Rewards a,Guardian_Death_Loot::Rewards b){
    ck(a.iron==b.iron&&a.flowers==b.flowers&&a.snowballs==b.snowballs,"exact reward counts");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"refuse existing fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"world settings");
    auto generator=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    generator->set_generation_algorithm(9);generator->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(generator);w.set_world_storage(f,generator->get_storage_key());w.set_vertical_radius(2);
    ready(w,{12.5f,240,8.5f});
    Village_System owner;owner.deserialize("VILLAGE_1 100\nG 41 8.5 240 8.5 8.5 240 8.5 100 \"\" 1\nG 42 14.5 240 8.5 14.5 240 8.5 1 \"\" 2\n");
    ck(owner.golem_count()==2,"actual models restored");
    std::string feedback;
    aim(owner,8.5f);
    ck(owner.interact(false,true,{8.5f,240,11},{B::Stone,1},true,feedback,1000.f),"actual iron guardian killed");
    ck(w.set_block_world(14,240,8,B::Water,0),"water for snow death");
    owner.damage_environment({12.5f,240,8.5f},w,false);
    const auto pending=owner.serialize();
    ck(pending.find("D 41 0 ")!=std::string::npos&&pending.find("D 42 1 ")!=std::string::npos,"both death records saved before publication");
    ck(pending.find("G 41 ")==std::string::npos&&pending.find("G 42 ")==std::string::npos,"no live actor after killing");
    Village_System recovered;recovered.deserialize(pending);
    Dropped_Item_Manager drops;
    ck(recovered.collect_guardian_rewards(w,drops)==2,"pending deaths published on exact resident chunk");
    auto a=Guardian_Death_Loot::roll(s.seed,41,false),b=Guardian_Death_Loot::roll(s.seed,42,true);
    same(items(drops),{a.iron,a.flowers,b.snowballs});
    ck(recovered.collect_guardian_rewards(w,drops)==0,"no duplicate on second tick");
    std::ostringstream loot;drops.save(loot);
    Village_System reopened;reopened.deserialize(recovered.serialize());
    Dropped_Item_Manager loaded;std::istringstream loot_stream(loot.str());ck(loaded.load(loot_stream),"physical loot persists");
    ck(reopened.collect_guardian_rewards(w,loaded)==0,"no duplicate across checkpoint");same(items(loaded),items(drops));
    // Unloaded pending death, duplicate row, and clashing live identity.
    reopened.deserialize("VILLAGE_1 100\nD 44 0 5000.5 240 8.5\nD 44 0 5000.5 240 8.5\nG 45 8.5 240 8.5 8.5 240 8.5 100 \"\" 1\nD 45 0 8.5 240 8.5\n");
    ck(reopened.collect_guardian_rewards(w,loaded)==0,"unloaded reward is deferred");
    auto saved=reopened.serialize();ck(saved.find("D 44 ")!=std::string::npos&&saved.find("D 45 ")==std::string::npos,"unique pending, live conflict rejected");
    ck(saved.find("D 44 ",saved.find("D 44 ")+1)==std::string::npos,"duplicate eliminated");
    ready(w,{5000.5f,240,8.5f});
    ck(reopened.collect_guardian_rewards(w,loaded)==1,"publishes after exact chunk arrival");
    ck(reopened.collect_guardian_rewards(w,loaded)==0,"no repeat after arrival");
    std::cout<<"PASS actual iron melee/projectile and snow environmental death; pending save/reopen, atomic physical drops and no duplicates, deferred unloaded records\n";
    return 0;
}catch(const std::exception& ex){std::cerr<<"FAIL "<<ex.what()<<'\n';return 1;}
