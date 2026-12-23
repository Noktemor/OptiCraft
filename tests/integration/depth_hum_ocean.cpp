#ifdef NDEBUG
#undef NDEBUG // This production-link fixture requires active validation even under Release.
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Ocean_Jellies.h"
#include "world/structures/Depth_Hum.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Mob_Voxel_Vision.h"
#include "physics/Liquid_Physics.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>
using V=glm::ivec3;
using B=Block_Types;
constexpr unsigned Species=unsigned(Aquatic::Kind::GiantJellyfish);
void load(Chunk_Manager& w,V at){
 const auto k=w.get_chunk_coords_for_world(at.x,at.y,at.z);
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(28);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end){
   w.update_player_position(at.x+.5f,at.y+.5f,at.z+.5f);
   std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
auto rows(const Mobs_Update& mobs){
 std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());std::string line;std::getline(in,line);
 const int version=line==Wild_Mob_Save::magic?10:9;assert(version==10||line==Wild_Mob_Save::v9_magic);std::vector<Wild_Mob_Save::Record> found;
 while(std::getline(in,line)){
   std::istringstream row(line);Wild_Mob_Save::Record r;assert(Wild_Mob_Save::read(row,r,version));
   if(r.group==Wild_Mob_Save::Group::Fauna&&r.kind==Species)found.push_back(r);
 }
 return found;
}
int main(int argc,char** argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 using namespace Ocean_Jellies;
 constexpr uint32_t seed=31337;
 auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);
 gen->set_classic_landmarks(true);
 std::optional<V> origin;
 for(int radius=1;radius<22&&!origin;++radius)for(int cz=-radius;cz<=radius&&!origin;++cz)
  for(int cx=-radius;cx<=radius&&!origin;++cx){
   if(std::max(std::abs(cx),std::abs(cz))!=radius||!Ocean_Regions::candidate(seed,cx,cz))continue;
   const auto [x,z]=Ocean_Regions::centre(seed,cx,cz);
   const auto y=gen->get_height(x,z);
   origin=gen->ocean_jelly_origin(x,y+6,z);
 }
 assert(origin);
 const auto first=*origin+posts[0],second=*origin+posts[1],lookout=*origin+V{24,13,37};
 const auto chest=*origin+V{12,5,24};
 std::cout<<"V9 temple "<<origin->x<<","<<origin->y<<","<<origin->z<<std::endl;
 const std::filesystem::path d(argv[1]);std::filesystem::create_directories(d);
 World_Settings st;st.seed=seed;st.generation_algorithm=9;st.classic_landmarks=true;
 World_File file(d/"world.json");assert(file.save(st));
 Chunk_Manager w(2,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
 load(w,first);load(w,second);load(w,lookout);load(w,chest);
 assert(w.get_block_world(chest.x,chest.y,chest.z)==B::Chest);
 assert(w.get_block_world(first.x,first.y,first.z)==B::Water&&w.get_block_world(second.x,second.y,second.z)==B::Water);

 Dropped_Item_Manager drops;Mobs_Update mobs;
 Mob_Player_View player;player.overworld=true;player.survival=false;
 player.position=glm::vec3(lookout)+glm::vec3(.5f);
 const auto update=[&](){return mobs.update_tick(.05f,player,w,drops);};
 for(int tick=0;tick<67;++tick)assert(!update().reef_pressure);
 const auto guards=rows(mobs);assert(guards.size()==2);
 const auto find_guard=[&](V post,const auto& patrols){
    const auto i=std::find_if(patrols.begin(),patrols.end(),[&](const auto& r){
        return glm::distance(r.position,center(post))<territory;
    });
    assert(i!=patrols.end());return i->position;
 };
 find_guard(first,guards);find_guard(second,guards);
 const auto follow=[&](){
    const auto pos=find_guard(first,rows(mobs));
    const auto bell=pos+glm::vec3(0,Aquatic::get(Aquatic::Kind::GiantJellyfish).height*.5f,0);
    for(const auto offset:{glm::vec3(0,.08f,1.55f),glm::vec3(0,.08f,-1.55f),glm::vec3(1.55f,.08f,0),
                           glm::vec3(-1.55f,.08f,0),glm::vec3(.5f,.08f,.5f)}){
        const auto feet=pos+offset,eye=feet+glm::vec3(0,player.eye_height,0);
        const auto body=feet+glm::vec3(0,player.body_height*.55f,0);
        if(!Liquid_Physics::eye_below_mining_waterline(w,eye)||!Liquid_Physics::point_in_water(w,body))continue;
        if(!Mob_Vision::clear({bell.x,bell.y,bell.z},{eye.x,eye.y,eye.z},[&](int x,int y,int z){
            const auto c=w.get_chunk_coords_for_world(x,y,z);
            return !w.is_chunk_loaded(c.x,c.y,c.z)||get_block_props(w.get_block_world(x,y,z)).is_solid;
        }))continue;
        player.position=feet;return;
    }
    assert(false&&"resident natural temple has no safe submerged viewing position");
 };
 for(int tick=0;tick<8;++tick){follow();const auto r=update();assert(!r.reef_pressure&&r.jellyfish_hits.empty());}
 player.survival=true;
 std::optional<glm::vec3> pulse;
 for(int tick=0;tick<20&&!pulse;++tick){
    follow();const auto r=update();pulse=r.reef_pressure;
 }
 assert(pulse&&glm::distance(*pulse,find_guard(first,rows(mobs)))<2.f);
 std::cout<<"Natural survival Depth Hum from guard at "<<pulse->x<<","<<pulse->y<<","<<pulse->z<<std::endl;
 player.iron_armor_pieces=4;
 unsigned sting=0;
 for(unsigned tick=0;tick<Depth_Hum::interval_ticks-1;++tick){
    follow();const auto r=update();assert(!r.reef_pressure);
    if(!r.jellyfish_hits.empty()){
        assert(r.jellyfish_hits.size()==1&&r.jellyfish_hits.front()==Ocean_Jellies::damage(4));
        ++sting;
    }
 }
 assert(sting>0);
 player.reef_pressure_active=true;
 player.reef_pressure_remaining=.05f;
 follow();assert(!update().reef_pressure);
 player.reef_pressure_active=false;
 player.reef_pressure_remaining=0.f;
 // The restored active save starts a six-second grace after expiry.
 for(unsigned tick=0;tick<Depth_Hum::recovery_ticks;++tick){follow();assert(!update().reef_pressure);}
 pulse.reset();
 for(int tick=0;tick<20&&!pulse;++tick){follow();pulse=update().reef_pressure;}
 assert(pulse&&glm::distance(*pulse,find_guard(first,rows(mobs)))<2.f);
 std::cout<<"PASS V9 resident temple: two naturally spawned giants, no Creative pulse/sting, nearby wet Survival pulse from guard bell, cooldown, active suppression, resumed pulse and unchanged iron-conducted sting."<<std::endl;
}
