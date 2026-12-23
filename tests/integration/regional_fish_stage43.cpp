#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Inventory.h"
#include "mobs/Aquatic_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Container_Session.h"
#include "world/crafting/Furnace.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/fishing/Fishing_Habitat.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

int main(int argc,char**argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 using B=Block_Types;using H=Fishing_Loot::Habitat;
 std::filesystem::create_directories(argv[1]);const auto path=std::filesystem::path(argv[1])/"world.json";
 const World_File file(path);World_Settings st;st.seed=31337;st.generation_algorithm=6;assert(file.save(st));
 auto flat=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);
 flat->set_generation_algorithm(6);
 Chunk_Manager world(1,false);world.set_world_generator(flat);world.set_world_storage(file,flat->get_storage_key());world.set_vertical_radius(1);
 const auto stop=std::chrono::steady_clock::now()+std::chrono::seconds(20);
 while(!world.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){
    world.update_player_position(16.5f,11.f,16.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
 }
 assert(world.is_chunk_loaded(0,0,0));
 const glm::ivec3 p{16,9,16},roof=p+glm::ivec3{0,4,0};
 auto put=[&](glm::ivec3 pos,B type,uint8_t meta=0){return world.set_block_world(pos.x,pos.y,pos.z,type,meta);};
 for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz)
   for(int dy:{-1,0})assert(put(p+glm::ivec3{dx,dy,dz},B::Water));
 const auto sample=[&](glm::ivec3 pos)->std::optional<Fishing_Line::Cell>{
    const auto c=world.get_chunk_coords_for_world(pos.x,pos.y,pos.z);
    if(!world.is_chunk_loaded(c.x,c.y,c.z))return {};
    return Fishing_Line::block_cell(world.get_block_world(pos.x,pos.y,pos.z),
                                   world.get_block_meta_world(pos.x,pos.y,pos.z));
 };
 assert(Fishing_Line::open_water(p,sample));
 const auto upper=p+glm::ivec3{0,1,0};
 assert(world.precipitation_open_column(upper));
 const auto bite_wait=[&]{
    Fishing_Line f;f.phase=Fishing_Line::Phase::Floating;
    f.position=glm::vec3(p)+glm::vec3(.5f,1.f,.5f);f.water_cell=p;f.timer=20;
    const auto eye=f.position;
    unsigned ticks=0;
    while(ticks<25 && f.phase!=Fishing_Line::Phase::Bite){
      const bool rain=(f.age+1)%4==0&&world.precipitation_open_column(upper);
      assert(f.tick(eye,sample,[]{return 20u;},rain));
      ++ticks;
    }
    assert(f.phase==Fishing_Line::Phase::Bite&&f.open_at_bite);
    return ticks;
 };
 auto in_rain=bite_wait();
 assert(put(roof,B::Stone));
 assert(!world.precipitation_open_column(upper));
 auto sheltered=bite_wait();
 assert(sheltered==20&&in_rain<sheltered);
 const auto edge=p+glm::ivec3{1,0,0};
 assert(world.set_block_meta_world(edge.x,edge.y,edge.z,1));
 assert(!Fishing_Line::open_water(p,sample));
 assert(world.set_block_meta_world(edge.x,edge.y,edge.z,0));
 assert(put(p+glm::ivec3{0,-1,0},B::Stone));
 assert(!Fishing_Line::open_water(p,sample));
 assert(Fishing_Loot::select(98,0,false,H::Ocean)==Fish_Food::copperfin);
 assert(Fishing_Loot::select(98,0,true,H::Ocean)==B::Coral_Tube);
 auto terrain=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);
 terrain->set_generation_algorithm(6);
 const auto coast=Fishing_Loot::habitat_at(*terrain,{4855,62,-1558});
 assert(coast==H::Ocean && Fishing_Loot::select(20,0,true,coast)==Fish_Food::copperfin);
 const auto inland=Fishing_Loot::habitat_at(*flat,p);
 assert(inland==H::Inland && Fishing_Loot::select(20,0,false,inland)==Fish_Food::silverfin);
 bool marsh=false;
 for(int z=3959;z<=3963&&!marsh;++z)for(int x=2272;x<=2279&&!marsh;++x){
   const int bed=terrain->get_height(x,z);
   marsh=Fishing_Loot::habitat_at(*terrain,{x,bed+1,z})==H::Marsh;
 }
 assert(marsh);
 std::cout<<"PASS real pond: sources admit treasure, current and shallow bottom do not; uncovered rain "<<in_rain<<" ticks vs roof "<<sheltered<<". Natural ocean and marsh recognized.\n";

 const std::array fish{
  std::pair{B::Raw_Fish,B::Cooked_Fish},
  std::pair{Fish_Food::silverfin,Fish_Food::roast_silverfin},
  std::pair{Fish_Food::copperfin,Fish_Food::roast_copperfin}};
 Inventory pack;pack.set_mode(Game_Mode::Survival);
 for(const auto [raw,cooked]:fish){
  auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);
  furnace.slots[Block_Entity_Slots::furnace_input]={raw,1};
  furnace.slots[Block_Entity_Slots::furnace_fuel]={B::Coal,1};
  assert(Furnace::tick(furnace,10.f,Smelting_Registry::get_instance()).completed);
  const auto meal=furnace.slots[Block_Entity_Slots::furnace_output];
  assert(meal.type==cooked&&meal.count==1);
  assert(get_block_props(raw).food_points==2&&get_block_props(cooked).food_points>=5);
  assert(Aquatic::tame_food(Aquatic::Kind::Cat,raw)&&Aquatic::breed_food(Aquatic::Kind::Axolotl,raw));
  assert(!Aquatic::tame_food(Aquatic::Kind::Cat,cooked)&&!Aquatic::breed_food(Aquatic::Kind::Axolotl,cooked));
  auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
  Container_Session craft;craft.open(table);
  table.slots[0]={B::Wooden_Bowl,1};table.slots[1]=meal;table.slots[2]={B::Baked_Potato,1};
  const auto chowder=craft.peek_crafting_output();
  assert(chowder.type==B::Fish_Chowder&&chowder.count==1);
  table.slots[1]={raw,1};assert(craft.peek_crafting_output().is_empty());
  table.slots[1]=meal;
  craft.quick_move(craft.get_output_slot_index(),pack);
  assert(table.slots[0].is_empty()&&table.slots[1].is_empty()&&table.slots[2].is_empty());
  assert(pack.try_add_stack_exact({raw,1})&&pack.try_add_stack_exact(meal));
  if(raw!=B::Raw_Fish)for(auto type:{raw,cooked}){
   assert(Localization::get().set_language("ru"));
   const auto ru=make_hud_slot({type,1});
   assert(Localization::get().set_language("en"));
   const auto en=make_hud_slot({type,1});
   assert(ru.name!=en.name&&en.name==get_block_props(type).name&&en.icon_uv.x!=en.icon_uv.z);
  }
 }
 assert(pack.has_resource(B::Fish_Chowder,3));
 Inventory restored;restored.deserialize(pack.serialize());
 for(const auto [raw,cooked]:fish)assert(restored.has_resource(raw,1)&&restored.has_resource(cooked,1));
 std::cout<<"PASS two regional fish plus old fish: cooked, chowder, raw pet foods, labels, and six saved item IDs."<<std::endl;
}
