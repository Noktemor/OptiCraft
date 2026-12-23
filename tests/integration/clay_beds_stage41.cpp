#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "entities/items/Dropped_Item.h"
#include "world/crafting/Furnace.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <set>
#include <thread>
#include <tuple>

using B=Block_Types;
using V=glm::ivec3;
constexpr B clay=static_cast<B>(800),fired=static_cast<B>(801);
constexpr V up{0,1,0};
void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<until){
  w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
B get(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
int main(int argc,char** argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 constexpr uint32_t seed=31337;
 auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
 gen->set_generation_algorithm(6);gen->set_classic_landmarks(true);
 std::vector<uint32_t> words,again;
 std::vector<V> lens;
 std::optional<V> sample;
 for(int r=0;r<=18&&!sample;++r)for(int cz=-r;cz<=r&&!sample;++cz)
  for(int cx=-r;cx<=r&&!sample;++cx){
   if(std::max(std::abs(cx),std::abs(cz))!=r)continue;
   for(int cy:{1,2}){
    words.clear();again.clear();
    Generation_Overlay overlay(cx,cy,cz,words),duplicate(cx,cy,cz,again);
    gen->place_clay_beds_in_chunk(overlay);
    gen->place_clay_beds_in_chunk(duplicate);
    assert(words==again);
    lens.clear();if(words.empty())continue;
    const V origin=V{cx,cy,cz}*32;
    std::set<std::tuple<int,int,int>> emitted;
    overlay.replay([&](int x,int y,int z,B t){
     const V p=origin+V{x,y,z};
     assert(t==clay&&emitted.emplace(x,y,z).second);
     assert(gen->get_block(p.x,p.y,p.z)!=clay);
     assert(gen->get_block(p.x,p.y+1,p.z)==B::Water&&gen->get_block(p.x,p.y+2,p.z)==B::Water);
     lens.push_back(p);
    },[](int,int,int,uint8_t){assert(false);});
    if(lens.size()<5)continue;
    again.clear();
    collect_generation_overlay(*gen,duplicate);
    assert(again.size()>=words.size()&&std::equal(words.begin(),words.end(),again.begin()));
    std::vector<uint32_t> native_words;
    Generation_Overlay native(cx,cy,cz,native_words,nullptr,nullptr,true);
    collect_generation_overlay(*gen,native);
    assert(native_words.size()>=words.size()+8192);
    assert(std::equal(words.begin(),words.end(),native_words.begin()));
    sample=lens.front();break;
   }
  }
 assert(sample);
 for(auto dimension:{Dimension_Id::Nether,Dimension_Id::End,Dimension_Id::Superflat}){
  World_Generator other("Classic",seed,dimension);
  auto p=*sample;
  words.clear();Generation_Overlay overlay(p.x>>5,p.y>>5,p.z>>5,words);
  other.place_clay_beds_in_chunk(overlay);assert(words.empty());
 }
 const std::filesystem::path dir=argv[1];std::filesystem::create_directories(dir);
 World_Settings settings;settings.seed=seed;settings.generation_algorithm=6;settings.classic_landmarks=true;
 const World_File file(dir/"world.json");assert(file.save(settings));
 const V p=*sample;
 for(bool reopen:{false,true}){
  Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,"Classic");w.set_vertical_radius(1);
  load(w,p);load(w,p+up);load(w,p+up+up);
  if(!reopen){
   assert(get(w,p)==clay&&get(w,p+up)==B::Water&&get(w,p+up+up)==B::Water);
   size_t live=0;
   for(auto q:lens)if(get(w,q)==clay)++live;
   assert(live>=5);
   Dropped_Item_Manager drops;std::function<void()> commit;
   assert(drops.prepare_player_drops(p,clay,true,0,{},commit));
   assert(w.set_block_world(p.x,p.y,p.z,B::Air));
   commit();assert(drops.get_items().size()==1);
   const auto raw=drops.get_items().front().stack;
   assert(raw.type==clay&&raw.count==1);
   auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);
   furnace.slots[Block_Entity_Slots::furnace_input]=raw;
   furnace.slots[Block_Entity_Slots::furnace_fuel]={B::Coal,1};
   assert(Furnace::tick(furnace,10.f,Smelting_Registry::get_instance()).completed);
   assert(furnace.slots[Block_Entity_Slots::furnace_output].type==fired);

   auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
   Container_Session craft;craft.open(table);
   for(unsigned i=0;i<9;++i)table.slots[i]={i==4?static_cast<B>(447):fired,1};
   const auto colored=craft.peek_crafting_output();
   assert(colored.type==static_cast<B>(752)&&colored.count==8);
   auto glaze=Block_Entity::make(Block_Entity_Type::Furnace);
   glaze.slots[Block_Entity_Slots::furnace_input]={colored.type,1};
   glaze.slots[Block_Entity_Slots::furnace_fuel]={B::Coal,1};
   assert(Furnace::tick(glaze,10.f,Smelting_Registry::get_instance()).completed);
   assert(glaze.slots[Block_Entity_Slots::furnace_output].type==static_cast<B>(768));
   assert(w.save_all());
  }else{
   assert(get(w,p)!=clay&&get(w,p+up)==B::Water);
  }
 }
 std::cout<<"PASS shallow natural clay patch, twice deterministic, input drop, original firing/dye/glaze, no refill at "
          <<p.x<<","<<p.y<<","<<p.z<<" ("<<lens.size()<<" written cells)\n";
}
