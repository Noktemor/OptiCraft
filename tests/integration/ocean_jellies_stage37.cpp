#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Ocean_Jellies.h"
#include "mobs/Mobs_Update.h"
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
 auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);gen->set_generation_algorithm(6);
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
 assert(!gen->ocean_jelly_origin(4855,41,-1558)); // known survey station, not a guarded temple
 const auto first=*origin+posts[0],second=*origin+posts[1],lookout=*origin+V{24,13,37};
 const auto chest=*origin+V{12,5,24};
 std::cout<<"Found temple "<<origin->x<<","<<origin->y<<","<<origin->z<<" at posts "
          <<first.x<<","<<first.y<<","<<first.z<<" and "<<second.x<<","<<second.y<<","<<second.z<<'\n';
 const std::filesystem::path d(argv[1]);std::filesystem::create_directories(d);
 World_Settings st;st.seed=seed;st.generation_algorithm=6;st.classic_landmarks=true;
 World_File file(d/"world.json");assert(file.save(st));
 std::string previous;
 for(int pass=0;pass<2;++pass){
    Chunk_Manager w(2,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
    load(w,first);load(w,second);load(w,lookout);
    assert(w.get_block_world(first.x,first.y,first.z)==B::Water&&w.get_block_world(second.x,second.y,second.z)==B::Water);
    load(w,chest);assert(w.get_block_world(chest.x,chest.y,chest.z)==B::Chest);
    Dropped_Item_Manager drops;Mobs_Update mobs;
    if(pass){std::istringstream in(previous);mobs.load_wild(in);}
    Mob_Player_View player;player.overworld=true;player.survival=true;player.position=glm::vec3(lookout)+glm::vec3(.5f);
    for(int tick=0;tick<67;++tick)mobs.update_tick(.05f,player,w,drops);
    auto giants=rows(mobs);assert(giants.size()==2);
    auto located=[&](V p,auto& list){
       auto it=std::find_if(list.begin(),list.end(),[&](const auto& r){return glm::distance(r.position,center(p))<territory;});
       assert(it!=list.end());return *it;
    };
    located(first,giants);located(second,giants);
    if(!pass){
       std::ostringstream file_contents;mobs.save_wild(file_contents);previous=file_contents.str();assert(w.save_all());continue;
    }
    const auto stand_close=[&]{
       auto current=rows(mobs);return located(first,current).position+glm::vec3(0,.08f,1.55f);
    };
    bool announced=false;
    for(int tick=0;tick<8&&!announced;++tick){
       player.position=stand_close();
       const auto r=mobs.update_tick(.05f,player,w,drops);
       assert(r.jellyfish_hits.empty());
       for(unsigned i=0;i<r.audio_count;++i)if(r.audio[i].sound==Audio::Sound::Jelly)announced=true;
    }
    assert(announced);
    player.position=glm::vec3(lookout)+glm::vec3(.5f);
    for(unsigned i=0;i<charge_ticks+2;++i)assert(mobs.update_tick(.05f,player,w,drops).jellyfish_hits.empty());
    // The telegraph is not damage. A diver who stays close takes the higher
    // conductivity sting in iron armor, once rather than once per tick.
    player.iron_armor_pieces=4;
    unsigned hit=0;
    for(unsigned i=0;i<cooldown_ticks+charge_ticks+6&&!hit;++i){
       player.position=stand_close();
       auto r=mobs.update_tick(.05f,player,w,drops);
       if(!r.jellyfish_hits.empty()){assert(r.jellyfish_hits.size()==1&&r.jellyfish_hits.front()==damage(4));++hit;}
    }
    assert(hit==1);
    auto current=rows(mobs);
    const auto p=located(first,current).position;
    const glm::vec3 eye=p+glm::vec3(0,.65f,2.f),look{0,0,-1};
    assert(mobs.aim(eye,look,4.f)>=0.f);
    Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=true;
    input.eye=eye;input.look_dir=look;input.world=&w;input.projectile_damage=100.f;input.player=player;input.player.position=eye;
    mobs.interact(input,drops);
    const auto left=rows(mobs);assert(left.size()==1);
    unsigned shards=0;for(const auto& drop:drops.get_items())if(drop.stack.type==B::Prismarine_Shard)shards+=drop.stack.count;
    assert(shards>=1&&shards<=2);
    player.position=glm::vec3(lookout)+glm::vec3(.5f);
    for(int tick=0;tick<145;++tick)mobs.update_tick(.05f,player,w,drops);
    assert(rows(mobs).size()==1);
 }
 std::cout<<"PASS two original sea patrols naturally populate a flooded temple, survive save/reload without duplicate, telegraph and miss a retreating diver, hit a diver in iron armor, yield treasure in combat; no immediate refill. Survey station remains quiet.\n";
}
