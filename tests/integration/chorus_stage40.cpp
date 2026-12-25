#include "glad/gl.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "world/blocks/Block_Interaction.h"
#include "world/crafting/Chorus_Cultivation.h"
#include "world/crafting/Crop_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <iostream>
using V=glm::ivec3;
using B=Block_Types;
constexpr V up{0,1,0},root{1025,95,-151},crown=root+up,soil=root-up;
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
uint8_t meta(Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
void set(Chunk_Manager& w,V p,B b){if(get(w,p)!=b)assert(w.set_block_world(p.x,p.y,p.z,b));}
int main(int argc,char** argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const std::filesystem::path dir=argv[1];std::filesystem::create_directories(dir);
 World_Settings st;st.seed=31337;st.generation_algorithm=6;st.dimension="end";
 World_File file(dir/"end.json");assert(file.save(st));
 auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::End);
 gen->set_generation_algorithm(6);
 for(int pass=0;pass<=1;++pass){
  Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
  load(w,soil);load(w,root);load(w,crown);
  Crop_Manager crop;
  std::vector<V> changes;
  auto tick=[&](float sec){crop.update(sec,w,changes);};
  if(pass==0){
   // Compatibility: old scalar row and moisture row remain readable.
   crop.deserialize("100 64 20 7 1 200\nF 100 63 20 6 0 0\n");
   assert(crop.size()==1);
   assert(crop.serialize().find("F 100 63 20 6 ")!=std::string::npos);
   crop.clear();
   set(w,root,B::Air);set(w,crown,B::Air);set(w,soil,B::Stone);
   Inventory pack;pack.set_mode(Game_Mode::Survival);
   auto* hand=pack.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Chorus_Fruit,1};
   auto sow=[&]{return pack.use_selected_after_commit(B::Chorus_Fruit,[&]{return crop.plant_chorus_world(root,w);});};
   assert(!sow()&&hand->count==1);
   set(w,soil,B::End_Stone);set(w,crown,B::Stone);
   assert(!sow()&&hand->count==1);
   set(w,crown,B::Air);
   assert(sow()&&hand->is_empty()&&meta(w,root)==Chorus_Cultivation::root);
   set(w,crown,B::Stone);tick(60);
   assert(get(w,crown)==B::Stone&&changes.empty());
   set(w,crown,B::Air);
   crop.update(60,w,changes,false,[&](V p){return p==crown;});
   assert(get(w,crown)==B::Air&&changes.empty());
   tick(31);
   assert(get(w,crown)==B::Air);
   assert(w.save_all());
   std::ofstream(dir/"crops_fixture.txt")<<crop.serialize();
   std::cout<<"PASS placement consumes exactly one on success; obstruction and occupied cell pause growth; pending growth saved\n";
  }else{
   std::ifstream saved(dir/"crops_fixture.txt");
   crop.deserialize(std::string(std::istreambuf_iterator<char>(saved),{}));
   assert(crop.size()==1&&meta(w,root)==Chorus_Cultivation::root);
   tick(18);assert(get(w,crown)==B::Air);
   tick(1);assert(get(w,crown)==B::Chorus_Plant&&meta(w,crown)==Chorus_Cultivation::crown);
   tick(60);const V raised=crown+up;
   assert(get(w,crown)==B::Chorus_Plant&&Chorus_Cultivation::is_stem(meta(w,crown)));
   assert(get(w,raised)==B::Chorus_Plant&&Chorus_Cultivation::is_crown(meta(w,raised)));
   assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
   auto* window=glfwCreateWindow(64,64,"Chorus harvest",nullptr,nullptr);assert(window);
   {
    Player player;player.set_position(glm::vec3(root)+glm::vec3(2.2f,0,.5f));
    Input_Manager input(window);Renderer renderer;Inventory pack;pack.set_mode(Game_Mode::Survival);
    Dropped_Item_Manager drops;Block_Interaction act;act.set_crop_manager(&crop);
    auto click=[&]{
     input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
     assert(input.latch_tick_input(true));input.begin_tick_input();
     act.update(1.f,glm::vec3(raised)+glm::vec3(.5f,2.1f,.5f),{0,-1,0},input,player,w,renderer,pack,drops);
    };
    click();
    assert(get(w,raised)==B::Air&&drops.get_items().size()==1);
    assert(drops.get_items().front().stack.type==B::Chorus_Fruit&&drops.get_items().front().stack.count==1);
    click();
    assert(drops.get_items().size()==1);
    tick(50);assert(get(w,raised)==B::Chorus_Plant);
    click();assert(get(w,raised)==B::Air&&drops.get_items().size()==2);
   }
   glfwDestroyWindow(window);glfwTerminate();
   set(w,soil,B::Air);tick(1);
   assert(get(w,root)==B::Air&&crop.size()==0);
   tick(100);
   assert(get(w,crown)==B::Air);
   std::cout<<"PASS saved crop matured across vertical chunk seam, real right-click harvest once per cycle, regrowth and lost root cleanup\n";
  }
 }
}
