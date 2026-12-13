#include "world/crafting/Farming_Interaction.h"
#include "world/chunks/Chunk_Manager.h"
#include "fire_route.inc"
#include "world/crafting/Sapling_Manager.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <optional>
#include <new>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0){fail_after=-1;throw std::bad_alloc();}if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
using B=Block_Types;using R=Crop_Manager::Compost_Result;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[unsigned(B::Stone)].is_solid=true;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
bool Sapling_Manager::is_sapling(Block_Types t){return t==B::Oak_Sapling||t==B::Spruce_Sapling||t==B::Birch_Sapling;}
struct Hit{B block_type=B::Composter;};struct Sound{glm::ivec3 p;B b;};
struct Fixture{
 Inventory inventory;Dropped_Item_Manager items;Chunk_Manager chunk_manager;Crop_Manager crops;Crop_Manager* m_crop_manager=&crops;
 glm::ivec3 target{2,2,2};B m_place_block=B::Air;Hit m_current_hit;std::optional<Sound> m_sound_event;std::optional<glm::ivec3> m_compost_drop;float m_action_cooldown=0;static constexpr float k_action_delay=.15f;using Block_Sound_Event=Sound;bool survival=true;
 explicit Fixture(int level=8,bool full=false,bool creative=false){survival=!creative;inventory.set_mode(creative?Game_Mode::Creative:Game_Mode::Survival);chunk_manager.blocks[target]=B::Composter;chunk_manager.meta[target]=level;if(full)for(size_t i=0;i<36;++i)*inventory.get_panel_slot_mutable(i)={B::Stone,64};}
 void action(){
 #include "compost_route.inc"
 }
 void run(int fail=-1){fail_after=fail;try{action();
 #ifdef BASELINE
 if(m_compost_drop){auto pos=*m_compost_drop;m_compost_drop.reset();items.spawn_from_mob(glm::vec3(pos)+glm::vec3(.5f,.35f,.5f),{B::Bone_Meal,1});}
 #endif
 }catch(const std::bad_alloc&){}fail_after=-1;}
 int level()const{return chunk_manager.meta.at(target);}int total(B b){int n=0;for(size_t i=0;i<36;++i){auto* s=inventory.get_panel_slot_mutable(i);if(s->type==b)n+=s->count;}for(auto& d:items.get_items())if(d.stack.type==b)n+=d.stack.count;return n;}
};
int main(){(void)Block_Registry::get_instance();int pass=0,total=0;auto check=[&](bool ok,const char* n){++total;pass+=ok;if(!ok)std::cout<<"FAIL "<<n<<'\n';};
 for(int f=0;f<12;++f){Fixture t(8,true);t.run(f);check((t.level()==8&&t.total(B::Bone_Meal)==0)||(t.level()==0&&t.total(B::Bone_Meal)==1),"full inventory allocation atomicity");t.run();check(t.level()==0&&t.total(B::Bone_Meal)==1,"retry exactly once");}
 for(int f=0;f<12;++f){Fixture t(8,true);t.chunk_manager.reject=true;t.run(f);check(t.level()==8&&t.total(B::Bone_Meal)==0,"rejected world edit");t.chunk_manager.reject=false;t.run();check(t.level()==0&&t.total(B::Bone_Meal)==1,"retry after rejection");}
 {Fixture t(8);t.run(0);check(t.level()==0&&t.total(B::Bone_Meal)==1&&t.items.size()==0,"empty hand no allocation");}
 {Fixture t(8,true);*t.inventory.get_panel_slot_mutable(0)={B::Bone_Meal,63};t.run(0);check(t.level()==0&&t.total(B::Bone_Meal)==64&&t.items.size()==0,"merge into compatible stack");}
 {Fixture t(8,true);auto* s=t.inventory.get_panel_slot_mutable(0);*s={B::Bone_Meal,1};s->custom_name="named";t.run();check(t.level()==0&&s->count==1&&t.items.size()==1,"named stack not merged");}
 {Fixture t(8,true,true);t.run(0);check(t.level()==0&&t.total(B::Bone_Meal)==0,"creative no reward");}
 {Fixture t(8);t.chunk_manager.loaded=false;t.run();check(t.level()==8&&t.total(B::Bone_Meal)==0&&t.chunk_manager.unloaded_reads==0,"unloaded composter no reads");}
 for(int mode=0;mode<4;++mode){Fixture t(0,false,mode==3);t.m_place_block=B::Wheat;*t.inventory.get_panel_slot_mutable(27)={mode==1?B::Stone:B::Wheat,2};t.chunk_manager.reject=mode==2;t.run();check(mode==0?(t.level()==1&&t.total(B::Wheat)==1):mode==3?(t.level()==1&&t.total(B::Wheat)==2):(t.level()==0&&t.inventory.get_hotbar_slot(0).count==2),"feeding payment");}
 // Real Fire_Simulation, with a no-allocation world edit and injected reserve failure.
 glm::ivec3 p{2,2,2};for(int f=0;f<4;++f){Chunk_Manager w;w.blocks[p]=B::Air;w.blocks[p-glm::ivec3(0,1,0)]=B::Stone;Fire_Simulation fire;bool ok=false;fail_after=f;try{ok=fire.ignite(p,w);}catch(const std::bad_alloc&){}fail_after=-1;std::ostringstream out;fire.save(out);check(ok?(w.blocks[p]==B::Fire&&!out.str().empty()):(w.blocks[p]==B::Air&&out.str().empty()),"ignition allocation atomicity");}
 {Chunk_Manager w;w.blocks[p]=B::Fire;Fire_Simulation fire;std::istringstream in("2 2 2 1\n");fire.load(in);w.reject=true;for(int i=0;i<4;++i)fire.tick(.25f,w);std::ostringstream out;fire.save(out);check(w.blocks[p]==B::Fire&&!out.str().empty(),"rejected extinguish retained");w.reject=false;for(int i=0;i<4;++i)fire.tick(.25f,w);check(w.blocks[p]==B::Air,"extinguish retry");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
