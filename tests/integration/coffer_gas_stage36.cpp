#include "glad/gl.h"
#include "input/Input_Manager.h"
#include "world/blocks/Block_Interaction.h"
#include "world/storage/Coffer_Payload.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "mobs/Mobs_Update.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include <cassert>
#include <filesystem>
#include <chrono>
#include <thread>
#include <sstream>
#include <iostream>
using B=Block_Types;
using V=glm::ivec3;
static void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end){
    w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
int main(int argc,char** argv){
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
 Status_Effects old;
 assert(old.deserialize("1 0 0 0 2 12 6 0 8 30 0"));
 assert(old.slots().size()==1&&old.has(Status_Effect::Invisibility));
 assert(get_block_props(B::Legacy_Purpur_Perch).drop_id==int(B::Purpur_Block));
 assert(!get_block_props(B::Legacy_Purpur_Perch).show_in_creative);
 assert(!std::filesystem::exists("assets/mobs/shulker.glb"));
 const auto cc=V{16,44,16};
 auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(6);
 World_Settings st;st.seed=31337;st.generation_algorithm=6;
 World_File file(dir/"world.json");assert(file.save(st));
 {
  Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);load(w,cc);
  auto set=[&](V p,B type){if(w.get_block_world(p.x,p.y,p.z)!=type)assert(w.set_block_world(p.x,p.y,p.z,type));};
  set(cc,B::Rift_Coffer);
  auto* c=w.get_block_entity(cc.x,cc.y,cc.z);
  assert(c&&c->slots.size()==27);c->slots[7]={B::Diamond,11};
  for(int x=13;x<=20;++x)for(int z=13;z<=20;++z)set({x,43,z},B::Stone);
  assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
  auto* window=glfwCreateWindow(64,64,"Coffer gas smoke test",nullptr,nullptr);assert(window);
  Input_Manager input(window);Renderer renderer;Block_Interaction action;Player player;
  player.set_position({14.6f,43.1f,16.5f});player.set_fall_damage_enabled(true);
  Inventory inventory;inventory.set_mode(Game_Mode::Survival);Dropped_Item_Manager drops;
  const glm::vec3 eye{14.6f,44.65f,16.5f},look{1,0,0};
  auto frame=[&](float dt){
      input.update();assert(input.latch_tick_input(true));input.begin_tick_input();
      action.update(dt,eye,look,input,player,w,renderer,inventory,drops);
  };
  auto button=[&](int id,int state){input.record_mouse_button_event(id,state);frame(.05f);};
  button(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);
  assert(action.has_container_open_request()&&action.consume_container_open_request()==cc&&!action.take_coffer_vent());
  button(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);
  frame(.20f);
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);
  auto vent=action.take_coffer_vent();
  assert(vent&&vent->block==cc&&vent->origin.x<16.f&&vent->origin.x>15.f);
  frame(.05f);assert(!action.take_coffer_vent());
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);assert(!action.take_coffer_vent());
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);
  unsigned shown=0;action.coffer_vents().visual([&](auto,auto){++shown;});assert(shown==1);
  action.tick_coffer_gas(1.5f);shown=0;action.coffer_vents().visual([&](auto,auto){++shown;});assert(!shown);
  action.tick_coffer_gas(2.6f);
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);assert(action.take_coffer_vent());
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);
  const auto vis=[&](glm::vec3 a,glm::vec3 b){
      return Hostile_Extras::clear_segment(a,b,[&](V q){const auto r=w.get_chunk_coords_for_world(q.x,q.y,q.z);
          return w.is_chunk_loaded(r.x,r.y,r.z)&&!get_block_props(w.get_block_world(q.x,q.y,q.z)).is_solid;});
  };
  const auto feet=player.get_position();
  assert(Coffer_Gas::reaches(vent->origin,feet-glm::vec3(.3f,0,.3f),feet+glm::vec3(.3f,1.8f,.3f),vis));
  auto before=player.get_health();player.take_damage(Coffer_Gas::damage);assert(before-player.get_health()==4);
  assert(!Coffer_Gas::reaches(vent->origin,{19,44,16},{19.6f,45.8f,16.6f},vis));
  assert(!Coffer_Gas::reaches(vent->origin,{9,44,16},{9.6f,45.8f,16.6f},vis));
  const auto mob=[&](unsigned kind,const char* label,glm::vec3 pos){
      Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=kind;r.hp=20;r.custom_name=label;r.position=pos;
      return r;
  };
  std::stringstream stream;
  stream<<Wild_Mob_Save::magic<<'\n';
  Wild_Mob_Save::write(stream,mob(0,"Zombie Front",{15.15f,44.f,17.15f}));
  Wild_Mob_Save::write(stream,mob(0,"Zombie Behind",{17.15f,44.f,16.5f}));
  Wild_Mob_Save::write(stream,mob(Wild_Mob_Save::retired_guard_kind,"Retired",{14.f,44.f,15.f}));
  Mobs_Update mobs;mobs.set_hostiles_enabled(true);mobs.load_wild(stream);
  Mob_Player_View view;view.position=eye;view.overworld=false;view.alive=false;
  (void)mobs.update_tick(.05f,view,w,drops);
  const Potion_Info pulse{Status_Effect::Instant_Damage,0.f,0};
  assert(mobs.splash_potion(vent->origin,Coffer_Gas::radius,pulse,vis,&drops,Coffer_Gas::damage)==1);
  std::stringstream after;mobs.save_wild(after);std::string line;std::getline(after,line);unsigned kept=0;
  const int version=line==Wild_Mob_Save::magic?10:9;assert(version==10||line==Wild_Mob_Save::v9_magic);
  while(std::getline(after,line)){
      std::istringstream row(line);Wild_Mob_Save::Record r;assert(Wild_Mob_Save::read(row,r,version));++kept;
      if(r.custom_name=="Zombie Front")assert(r.hp==16.f);
      else {assert(r.custom_name=="Zombie Behind"&&r.hp==20.f);}
  }
  assert(kept==2);
  std::cout<<"PASS mouse right click opens; left hit emits on contact face with cooldown, particle lifetime, 4 damage to player and exposed undead, blocked and distant targets unaffected; obsolete mob and effect ignored.\n";
  button(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);
  for(int t=0;t<100&&w.get_block_world(cc.x,cc.y,cc.z)==B::Rift_Coffer;++t)button(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);
  assert(w.get_block_world(cc.x,cc.y,cc.z)==B::Air);
  const auto it=std::find_if(drops.get_items().begin(),drops.get_items().end(),[](const auto& k){return k.stack.type==B::Rift_Coffer;});
  assert(it!=drops.get_items().end());
  assert(w.place_coffer_world(cc,it->stack));
  assert(w.get_block_entity(cc.x,cc.y,cc.z)->slots[7].count==11);
  assert(w.save_all());
  glfwDestroyWindow(window);glfwTerminate();
 }
 {
  Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);load(w,cc);
  const auto* c=w.get_block_entity(cc.x,cc.y,cc.z);
  assert(c&&c->slots[7].type==B::Diamond&&c->slots[7].count==11);
 }
 std::cout<<"PASS actual coffer mining, contained-item drop, placement and disk persistence preserve all 11 diamonds.\n";
}
