// Actual Inventory, Status_Effects and projectile manager; extracted food route.
#include "entities/player/Inventory.h"
#include "entities/effects/Status_Effects.h"
#include "entities/items/Dropped_Item.h"
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Crop_Manager.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Items.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <algorithm>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[unsigned(B::Bread)].food_points=5;m_properties[unsigned(B::Bow)].max_durability=10;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Block_Entity_Type block_entity_type_for(B){return Block_Entity_Type::None;}
bool Crop_Manager::is_farmland(B b){return b==B::Farmland||b==B::Farmland_Wet;}
struct Food_Route {
 struct {bool hit=false;B block_type=B::Air;} m_current_hit;
 bool m_entity_targeted=false;float m_eat_timer=0,m_eat_progress=0,m_action_cooldown=0; B m_eating_type=B::Air;int m_eating_slot=-1;
 static constexpr int MOUSE_BUTTON_RIGHT=1;static constexpr float k_action_delay=.1f;
 struct {bool can_eat()const{return true;}bool is_alive()const{return true;}int eaten=0;void eat(int,float){++eaten;}} player;
 struct {bool is_mouse_button_held(int)const{return true;}} input;
 void tick(Inventory& inventory,float delta_time){const bool survival=inventory.get_mode()==Game_Mode::Survival;
 #include "food_route.inc"
 }
};
static bool shot(Inventory& i,Dropped_Item_Manager& m,B held){
 auto publish=[&]{return m.spawn_thrown({held==B::Bow?B::Arrow:held,1},{0,0,0},{1,0,0});};
#ifdef BASELINE
 const bool survival=i.get_mode()==Game_Mode::Survival;
 if(held==B::Bow&&survival&&!i.has_resource(B::Arrow))return false;
 if(!publish())return false;
 if(survival){if(held==B::Bow)i.remove_resource(B::Arrow,1);else i.consume_selected(1);}return true;
#else
 return held==B::Bow?i.use_ammo_after_commit(B::Bow,B::Arrow,publish):i.use_selected_after_commit(held,publish);
#endif
}
int main(){int total=0,passed=0;auto check=[&](bool b,const char* s){++total;passed+=b;if(!b)std::cout<<"FAIL "<<s<<'\n';};
 (void)Block_Registry::get_instance();
 for(int slot=1;slot<9;++slot){Inventory i;i.set_mode(Game_Mode::Survival);i.select_index(slot);*i.get_panel_slot_mutable(27)={B::Bread,7};*i.get_panel_slot_mutable(27+slot)={B::Bread,2};Food_Route f;f.tick(i,Config::eat_duration);check(f.player.eaten==1&&i.get_hotbar_slot(0).count==7&&i.get_hotbar_slot(slot).count==1,"food charged exact slot");}
 for(int slot=1;slot<9;++slot){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={B::Bread,2};*i.get_panel_slot_mutable(27+slot)={B::Bread,2};Food_Route f;f.tick(i,Config::eat_duration*.75f);i.select_index(slot);f.tick(i,Config::eat_duration*.25f);check(f.player.eaten==0&&i.get_hotbar_slot(0).count==2&&i.get_hotbar_slot(slot).count==2,"slot switch cancels food timer");}
 {Inventory i;i.set_mode(Game_Mode::Survival);auto& s=*i.get_panel_slot_mutable(27);s={B::Bread,2};s.custom_name="a very long named food item for fault injection";bool ok=true;fail_after=0;try{ok=i.get_selected_block()==B::Bread;Food_Route f;f.tick(i,Config::eat_duration);ok&=f.player.eaten==1;}catch(std::bad_alloc&){ok=false;}fail_after=-1;check(ok&&s.count==1,"named food no allocation");}
 for(auto held:{B::Snowball,B::Rift_Crystal,B::Potion_Speed,B::Bow})for(bool stale:{false,true}){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={stale?B::Dirt:held,2};*i.get_panel_slot_mutable(0)={B::Arrow,4};Dropped_Item_Manager m;auto before=i.serialize();bool ok=shot(i,m,held);check(stale?(!ok&&m.size()==0&&i.serialize()==before):(ok&&m.size()==1&&(held==B::Bow?i.get_panel_slot(0).count==3:i.get_hotbar_slot(0).count==1)),"projectile stale selection or exact payment");}
 for(auto held:{B::Snowball,B::Bow}){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={held,2};*i.get_panel_slot_mutable(0)={B::Arrow,4};Dropped_Item_Manager m;auto before=i.serialize();bool ok=false;for(int n=0;n<Config::dropped_projectile_max_count;++n)m.spawn_thrown({B::Arrow,1},{0,0,0},{1,0,0});ok=shot(i,m,held);check(!ok&&i.serialize()==before&&m.size()==Config::dropped_projectile_max_count,"projectile capacity denial preserves inventory");}
 for(auto held:{B::Snowball,B::Bow}){Inventory i;*i.get_panel_slot_mutable(27)={held,1};Dropped_Item_Manager m;auto before=i.serialize();check(shot(i,m,held)&&m.size()==1&&i.serialize()==before,"creative no debit");}
 {Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={B::Bow,1};Dropped_Item_Manager m;check(!shot(i,m,B::Bow)&&m.size()==0,"bow without ammunition denied");}
 for(int n=0;n<5;++n){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={B::Potion_Speed,2};Status_Effects e;auto before=i.serialize();bool ok=false;fail_after=n;try{ok=i.use_selected_after_commit(B::Potion_Speed,[&]{e.apply(Status_Effect::Speed,10,0);return true;});}catch(std::bad_alloc&){}fail_after=-1;check(ok?(e.has(Status_Effect::Speed)&&i.get_hotbar_slot(0).count==1):(!e.has(Status_Effect::Speed)&&before==i.serialize()),"effect allocation fault atomicity");}
 for(auto held:{B::Snowball,B::Bow})for(int n=0;n<5;++n){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={held,2};*i.get_panel_slot_mutable(0)={B::Arrow,4};Dropped_Item_Manager m;auto before=i.serialize();bool ok=false;fail_after=n;try{ok=shot(i,m,held);}catch(std::bad_alloc&){}fail_after=-1;check(ok?(m.size()==1&&(held==B::Bow?i.get_panel_slot(0).count==3:i.get_hotbar_slot(0).count==1)):(m.size()==0&&before==i.serialize()),"projectile allocation fault atomicity");}
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
