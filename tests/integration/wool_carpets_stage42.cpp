#include "glad/gl.h"
#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Player.h"
#include "entities/items/Dropped_Item.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Container_Session.h"
#include "world/blocks/Wool_Carpet.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <set>
#include <thread>
#include <tuple>

using B=Block_Types;
using V=glm::ivec3;
constexpr V up{0,1,0};
constexpr B type(int i){return static_cast<B>(i<2?412+i:1140+i-2);}
constexpr B wool(int i){return static_cast<B>(i<2?261+i:463+i-2);}
constexpr V spot(int i){return V{8+(i%4)*2,97,8+(i/4)*2};}
void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end){
  w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
B get(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
int main(int argc,char** argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const auto& registry=Block_Registry::get_instance();
 for(auto id:{1137,1138,1139,1154})assert(!Wool_Carpet::is(static_cast<B>(id)));
 auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
 Container_Session craft;craft.open(table);
 std::set<std::tuple<float,float,float,float>> colors;
 for(int i=0;i<16;++i){
  const B t=type(i);
  assert(Wool_Carpet::palette_index(t)==i&&registry.is_known(Block_ID(t)));
  const auto& prop=get_block_props(t);
  Shape_Box boxes[16];
  assert(prop.shape==Block_Shape::Carpet&&shape_boxes(prop.shape,0,boxes)==1);
  assert(boxes[0].hi==glm::vec3(1.f,1.f/16,1.f));
  const auto u=prop.textures.top;
  assert(u.x!=u.z&&u.y!=u.w&&colors.emplace(u.x,u.y,u.z,u.w).second);
  if(i>=2)assert(u==get_block_props(wool(i)).textures.top);
  for(const auto* language:{"en","ru"}){
   assert(Localization::get().set_language(language));
   const auto label=make_hud_slot({t,1});
   assert(!label.empty&&!label.as_cube);
   if(std::string(language)=="en")assert(label.name==prop.name);
   else assert(label.name.ends_with("ковёр"));
  }
  table.slots[0]={wool(i),1};table.slots[1]={wool(i),1};
  const auto out=craft.peek_crafting_output();
  assert(out.type==t&&out.count==3);
  table.slots[1]={wool((i+1)%16),1};
  assert(craft.peek_crafting_output().is_empty());
 }
 std::cout<<"PASS all 16 paired-wool recipes, no mixed recipes, accurate hit boxes, unique texture references, two UI locales\n";
 const std::filesystem::path path=argv[1];std::filesystem::create_directories(path);
 const World_File file(path/"world.json");
 World_Settings st;st.seed=31337;st.generation_algorithm=6;assert(file.save(st));
 auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
 assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
 auto* window=glfwCreateWindow(64,64,"Carpet placement",nullptr,nullptr);assert(window);
 for(bool reopened:{false,true}){
  Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,"Classic");w.set_vertical_radius(1);load(w,spot(0));
  Player player;player.set_position({5.5f,97.f,5.5f});Renderer renderer;
  Inventory bag;bag.set_mode(Game_Mode::Survival);
  Dropped_Item_Manager drops;Input_Manager input(window);
  auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
  auto click=[&](glm::vec3 eye,glm::vec3 direction){
   Block_Interaction act;act.set_place_block(bag.get_selected_block());
   input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
   assert(input.latch_tick_input(true));input.begin_tick_input();
   act.update(.5f,eye,direction,input,player,w,renderer,bag,drops);
  };
  for(int i=0;i<16;++i){
   const V q=spot(i);
   if(!reopened){
    assert(w.set_block_world(q.x,q.y-1,q.z,B::Stone));
    *hand={type(i),3};
    if(i==0){
     click(glm::vec3(q)+glm::vec3(2.3f,-.5f,.5f),{-1,0,0});
     assert(hand->count==3&&get(w,q+V{1,-1,0})==B::Air);
    }
    click(glm::vec3(q)+glm::vec3(.5f,2.5f,.5f),{0,-1,0});
    assert(hand->count==2);
   }
   assert(get(w,q)==type(i)&&w.get_block_meta_world(q.x,q.y,q.z)==0);
   if(reopened){
    std::function<void()> loot;
    assert(drops.prepare_player_drops(q,type(i),true,0,{},loot));
    loot();
    assert(drops.get_items().back().stack.type==type(i)&&drops.get_items().back().stack.count==1);
   }
  }
  if(!reopened)assert(w.save_all());
 }
 glfwDestroyWindow(window);glfwTerminate();
 std::cout<<"PASS real right-click placement on solid support, side rejected, all colors reload and keep their drop\n";
}
