// Execute the production right-click branch, real inventory, cargo and physical
// drop manager. Lightweight target fixtures avoid model/GL initialization.
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "entities/animals/Breeding.h"
#include "entities/animals/Pig.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Passive_Animal.h"
#include "audio/WorldAudio.h"
#include "aquatic_route.inc"
#include <cstdlib>
#include <iostream>
#include <new>
#include <algorithm>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
using B=Block_Types;using K=Aquatic::Kind;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[unsigned(B::Shears)].max_durability=10;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
struct Player {bool alive=true;glm::vec3 position{};};
struct Input {bool right_click=true,survival=true;B held_block=B::Air;Item_Stack held_stack;Inventory* inventory=nullptr;Player player;std::function<bool(glm::vec3)> blocked;std::function<void(const std::string&)> chat;};
struct Mob_Result {bool cancel_block_actions=false,consume_held_item=false,damage_held_tool=false,set_riding=false,riding=false,set_player_position=false;glm::vec3 player_position{};void sound(Audio::Sound,glm::vec3,float=1,unsigned=2){};};
struct Animal {
 Breeding_State m_breeding;bool m_dying=false,m_has_wool=true;float m_wool_regrow_seconds=0;Passive_Kind m_kind=Passive_Kind::Cow; B last=B::Air;
 struct {bool fail=false;void set_hidden_material_matching(const std::string&){if(fail)throw std::bad_alloc();}} m_mob;
 Breeding_State& breeding(){return m_breeding;} bool is_dying()const{return m_dying;}bool is_baby()const{return m_breeding.is_baby();}bool has_wool()const{return m_has_wool;}Passive_Kind kind()const{return m_kind;} bool accepts_food(B b)const{return b==B::Wheat;}glm::vec3 get_position()const{return {};}
 bool feed(B b){if(!Horse::accepts_food(b)||m_dying||!m_breeding.can_be_fed())return false;last=b;m_breeding.start_love();return true;}
 bool shear(){
 #include "shear_route.inc"
 }
};
struct Creature {K kind;Pets::State pet;bool owned=false,trusted=false,dead=false;float health,panic=0;unsigned think=0;glm::vec3 position{},desired{},velocity{};std::shared_ptr<Block_Entity> cargo; explicit Creature(K k):kind(k),health(Aquatic::get(k).hp){}bool is_dying()const{return dead;}glm::vec3 seat()const{return position+glm::vec3(0,3.02f,0);}};
struct Route {Creature* m_target_aquatic=nullptr;Animal* m_target_passive=nullptr,*m_target_pig=nullptr,*m_target_horse=nullptr;std::mt19937 m_aquatic_rng{7};Creature* m_ridden_slime=nullptr;glm::vec3 m_last_seat_position{};bool m_dismount_requested=false;bool is_riding()const{return m_ridden_slime;}Mob_Result mount(Animal&,Player){Mob_Result r;r.set_riding=true;return r;}
 Mob_Result run(const Input& input,Dropped_Item_Manager& drops){Mob_Result result;const bool survival=input.survival;
 #include "mob_route.inc"
 return result;}
 Mob_Result interact(Input& in,Dropped_Item_Manager& d){auto r=run(in,d);
 #ifdef BASELINE
 if(r.consume_held_item)in.inventory->consume_selected();if(r.damage_held_tool)in.inventory->damage_selected_tool();
 #endif
 return r;}
};
struct Fixture {Inventory i;Input in;Dropped_Item_Manager drops;Route r;Fixture(B item,int count=2,bool creative=false){i.set_mode(creative?Game_Mode::Creative:Game_Mode::Survival);*i.get_panel_slot_mutable(27)={item,count};in.inventory=&i;in.held_block=item;in.held_stack=i.get_selected_stack();in.survival=!creative;}int count(){return i.get_hotbar_slot(0).count;}void run(){try{r.interact(in,drops);}catch(const std::bad_alloc&){}catch(const std::runtime_error&){} }void stale(){*i.get_panel_slot_mutable(27)={B::Stone,4};}};
int main(){(void)Block_Registry::get_instance();int total=0,pass=0;auto check=[&](bool x,const char* name){++total;pass+=x;if(!x)std::cout<<"FAIL "<<name<<'\n';};
 for(auto k:{K::Dog,K::Cat,K::Wolf,K::Ocelot})for(int mode=0;mode<4;++mode){B food=k==K::Cat||k==K::Ocelot?B::Raw_Fish:B::Bone;Fixture f(food,2,mode==3);Creature a(k);f.r.m_target_aquatic=&a;if(mode==1)f.in.chat=[](auto const&){throw std::runtime_error("chat");};if(mode==2)f.stale();f.run();check(mode==2?(f.count()==4&&!a.owned&&!a.pet.tamed&&!a.trusted):(f.count()==(mode==3?2:1)&& (mode!=3||a.owned)),"taming/trust payment and feedback");}
 for(auto k:{K::Dog,K::Cat,K::Wolf})for(int mode=0;mode<3;++mode){Fixture f(k==K::Cat?B::Raw_Fish:B::Raw_Beef);Creature a(k);a.pet.tamed=true;a.health-=5;f.r.m_target_aquatic=&a;float before=a.health;if(mode==1)f.stale();if(mode==2)f.in.player.alive=false;f.run();check(mode==0?(a.health==before+4&&f.count()==1):(a.health==before&&f.count()==(mode==1?4:2)),"pet healing admission");}
 for(auto k:{K::Rabbit,K::Axolotl,K::Dog})for(int mode=0;mode<3;++mode){Fixture f(k==K::Rabbit?B::Carrot:k==K::Axolotl?B::Raw_Fish:B::Raw_Beef);Creature a(k);a.pet.tamed=k==K::Dog;f.r.m_target_aquatic=&a;if(mode==1)f.in.chat=[](auto const&){throw std::runtime_error("chat");};if(mode==2)f.stale();f.run();check(mode==2?(a.pet.love==0&&f.count()==4):(a.pet.love==Pets::love_ticks&&f.count()==1),"aquatic breeding and chat");}
 for(int kind=0;kind<3;++kind)for(int mode=0;mode<5;++mode){Fixture f(kind==0?B::Carrot:B::Wheat,2,mode==4);Animal a;if(kind==0)f.r.m_target_pig=&a;if(kind==1)f.r.m_target_passive=&a;if(kind==2)f.r.m_target_horse=&a;if(mode==1)f.stale();if(mode==2)a.m_dying=true;if(mode==3)f.in.chat=[](auto const&){throw std::runtime_error("chat");};f.run();check(mode==1||mode==2?(!a.breeding().in_love()&&f.count()==(mode==1?4:2)):(a.breeding().in_love()&&f.count()==(mode==4?2:1)),"land breeding and stale/dead target");}
 for(int mode=0;mode<6;++mode){Fixture f(B::Chest,4,mode==5);Creature a(K::SlimeJellyfish);f.r.m_target_aquatic=&a;if(mode==1)f.in.chat=[](auto const&){throw std::runtime_error("chat");};if(mode==2)f.stale();if(mode==3)a.dead=true;if(mode==4)f.in.player.alive=false;f.run();check(mode>=2&&mode<=4?(!a.cargo&&!a.owned&&f.count()==4): (a.cargo&&a.cargo->slots.size()==27&&a.owned&&f.count()==(mode==5?4:3)),"cargo payment and admission");}
 {Fixture f(B::Chest,4);Creature a(K::SlimeJellyfish);f.r.m_target_aquatic=&a;for(int n=0;n<4;++n)f.run();check(a.cargo&&a.cargo->slots.size()==81&&f.count()==1,"fourth chest rejected");}
 for(int existing=0;existing<2;++existing)for(int n=0;n<5;++n){Fixture f(B::Chest);Creature a(K::SlimeJellyfish);f.r.m_target_aquatic=&a;if(existing){a.cargo=std::make_shared<Block_Entity>();Aquatic::attach_chest(*a.cargo);a.cargo->slots[0]={B::Stone,3};a.owned=true;}auto prior=a.cargo;fail_after=n;f.run();fail_after=-1;bool ok=f.count()==1;check(ok?(a.cargo&&a.cargo->slots.size()==size_t(existing?54:27)&&a.owned&&(!existing||a.cargo->slots[0].count==3)):(f.count()==2&&a.cargo==prior&&(!existing||a.cargo->slots.size()==27)&&a.owned==bool(existing)),"cargo allocation fault");}
 for(int mode=0;mode<7;++mode){Fixture f(B::Shears,1,mode==6);Animal a;a.m_kind=Passive_Kind::Sheep;f.r.m_target_passive=&a;if(mode==1)f.stale();if(mode==2)a.m_dying=true;if(mode==3)a.m_breeding.make_baby();if(mode==4)a.m_mob.fail=true;if(mode==5)f.in.chat=[](auto const&){throw std::runtime_error("chat");};f.run();bool success=mode==0||mode>=5;check(success?(!a.has_wool()&&f.drops.size()==1&&f.i.get_hotbar_slot(0).damage==(mode==6?0:1)):(a.has_wool()&&f.drops.size()==0&&f.i.get_hotbar_slot(0).damage==0),"shearing atomicity");}
 for(int n=0;n<7;++n){Fixture f(B::Shears,1);Animal a;a.m_kind=Passive_Kind::Sheep;f.r.m_target_passive=&a;fail_after=n;f.run();fail_after=-1;bool ok=!a.has_wool();check(ok?(f.drops.size()==1&&f.i.get_hotbar_slot(0).damage==1):(f.drops.size()==0&&f.i.get_hotbar_slot(0).damage==0),"shearing allocation fault");}
 {Fixture f(B::Shears,1);Animal a;a.m_kind=Passive_Kind::Sheep;f.r.m_target_passive=&a;f.i.get_panel_slot_mutable(27)->damage=9;f.in.held_stack=f.i.get_selected_stack();f.run();f.run();check(!a.has_wool()&&f.drops.size()==1&&f.count()==0,"last durability and repeated action");}
 {Fixture f(B::Air,0);Creature a(K::Dog);a.pet.tamed=true;f.r.m_target_aquatic=&a;f.stale();f.run();check(!a.pet.sitting&&f.count()==4,"stale empty hand");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
