#include "rendering/atlas/Atlas_Registry.h"
#include "world/enchanting/Anvil.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <thread>
#include <tuple>
using B=Block_Types;
static void load(Chunk_Manager& chunks,int x,int y,int z){
 const auto c=chunks.get_chunk_coords_for_world(x,y,z);
 const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!chunks.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<limit){
  chunks.update_player_position(x+.5f,y+.5f,z+.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
 }
 assert(chunks.is_chunk_loaded(c.x,c.y,c.z));
}
int main(int argc,char** argv){
 assert(argc==3);
 assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const std::string mode=argv[1];
 const std::filesystem::path p=argv[2];
 std::filesystem::create_directories(p);
 const World_File file(p/"world.json"); World_Settings st;st.generation_algorithm=6;st.seed=31337;st.classic_landmarks=true;
 assert(file.save(st));
 auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Overworld);
 gen->set_generation_algorithm(6);gen->set_classic_landmarks(true);
 // Known real Forest Lodge from the normal seed-31337 planner.
 constexpr int x=4846,y=61,z=-10039;
 const auto public_cache=gen->temple_chest_info(x+20,y+6,z+22);
 assert(public_cache && !public_cache->hidden && public_cache->kind==Temple_Kind::ForestLodge);
 std::cout<<"forest site origin "<<x<<","<<y<<","<<z<<std::endl;
 Chunk_Manager chunks(1,false); chunks.set_world_generator(gen);
 chunks.set_world_storage(file,"Classic");chunks.set_vertical_radius(1);
 const auto block=[&](int lx,int ly,int lz){load(chunks,x+lx,y+ly,z+lz);return chunks.get_block_world(x+lx,y+ly,z+lz);};
 const auto chest=[&](int lx,int ly,int lz){
  assert(block(lx,ly,lz)==B::Chest);
  auto* e=chunks.get_block_entity(x+lx,y+ly,z+lz); assert(e);return e;
 };
 const auto contains=[](const Block_Entity* e,B id){return std::any_of(e->slots.begin(),e->slots.end(),[&](const auto& s){return s.type==id&&!s.is_empty();});};
 if(mode=="baseline"){
  assert(block(26,1,26)!=B::Anvil);
  assert(contains(chest(20,6,22),B::Pumpkin_Seeds));
  // Player-owned edit must survive loading the same region in the new build.
  assert(chunks.set_block_world(x+24,y+6,z+24,B::Cobblestone));
  for(const auto pos:{std::tuple{22,1,26},std::tuple{23,4,22},std::tuple{26,1,26},std::tuple{27,1,25}})
   block(std::get<0>(pos),std::get<1>(pos),std::get<2>(pos));
 }else if(mode=="older"){
  assert(block(26,1,26)!=B::Anvil && block(24,6,24)==B::Cobblestone);
  assert(contains(chest(20,6,22),B::Pumpkin_Seeds));
 }else{
  assert(mode=="new"||mode=="reopen");
  assert(contains(chest(20,6,22),B::Pumpkin_Seeds));
  assert(block(26,1,26)==B::Anvil);
  auto* anvil=chunks.get_block_entity(x+26,y+1,z+26);
  assert(anvil && anvil->type==Block_Entity_Type::Anvil);
  assert(block(26,1,25)==B::Crafting_Table);
  for(int dz=0;dz<4;++dz)for(int lx:{23,24}){
   const int foot=5-dz;
   assert(block(lx,foot-1,22+dz)==B::Spruce_Stairs);
   assert(chunks.get_block_meta_world(x+lx,y+foot-1,z+22+dz)==Block_Meta::facing_north);
   assert(block(lx,foot,22+dz)==B::Air && block(lx,foot+1,22+dz)==B::Air);
  }
  assert(block(23,1,26)==B::Air && block(23,2,26)==B::Air);
  auto* cache=chest(25,1,26);
  assert(block(25,2,26)==B::Air);
  assert(contains(cache,B::Iron_Ingot)==(mode=="new"));
  if(mode=="new")for(auto& s:cache->slots)if(s.type==B::Iron_Ingot){
   const auto offer=Anvil::offer({static_cast<B>(92),1,45},s);
   assert(offer.cost>0 && offer.donor_count<=s.count && offer.result.damage<45);
   s={};
  }
 }
 if(mode!="older")assert(chunks.save_all());
 std::cout<<"PASS real forest workshop "<<mode<<std::endl;
}
