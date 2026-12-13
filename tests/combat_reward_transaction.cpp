// Real physical item manager + extracted production damage and reward admission.
#include "entities/items/Dropped_Item.h"
#include "mobs/Aquatic_Mob.h"
#include "mobs/Death_Admission.h"
#include "mobs/Celestial_Boss_Rules.h"
#include <cstdlib>
#include <iostream>
#include <new>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
using B=Block_Types;
struct Creature {
 using Kind=Aquatic::Kind;Kind kind=Kind::Fish;float health=4,hurt=0,panic=0;glm::vec3 position{},desired{};Status_Effects status;
 bool is_dying()const{return health<=0;}static auto& get(Kind k){return Aquatic::get(k);}
 #include "combat_damage.inc"
};
struct Fixture {
 Creature mob; Dropped_Item_Manager drops;int xp=30;bool survival=true;bool hit=true;glm::vec3 attacked_position{};
 bool attack(float d){
 #ifdef BASELINE
  if(mob.take_damage(d,{})){if(survival){drops.spawn_experience({},xp);drops.spawn_from_mob({},Item_Stack{B::Raw_Fish,2});drops.spawn_from_mob({},Item_Stack{B::Leather,3});}return true;}return false;
 #else
  #include "combat_strike.inc"
  return strike([&](Death_Admission gate){return mob.take_damage(d,{},gate);},[&](auto,auto& loot,int& reward){reward=xp;loot.push_back({B::Raw_Fish,2});loot.push_back({B::Leather,3});});
 #endif
 }
 int points(){int n=0;for(const auto& i:drops.get_items())n+=i.experience;return n;}
 bool complete(){return points()==xp&&drops.size()==size_t((xp+6)/7+2);}
};
int main(){(void)Block_Registry::get_instance();int pass=0,total=0;auto ck=[&](bool ok,const char* label){++total;pass+=ok;if(!ok)std::cout<<"FAIL "<<label<<'\n';};
 {Fixture f;f.attack(1);ck(f.mob.health==3&&f.drops.size()==0,"nonlethal no loot");f.attack(100);ck(f.mob.health==3&&f.drops.size()==0,"immunity no loot");}
 {Fixture f;f.mob.status.apply(Status_Effect::Resistance,10,2);f.attack(5);ck(!f.mob.is_dying()&&f.drops.size()==0,"resistance precedes admission");}
 {Fixture f;f.survival=false;f.attack(100);ck(f.mob.is_dying()&&f.drops.size()==0,"creative no reward");}
 {Fixture f;f.attack(100);ck(f.mob.is_dying()&&f.complete(),"complete loot and xp");f.attack(100);ck(f.complete(),"duplicate hit no duplicate reward");}
 for(int n=0;n<15;++n){Fixture f;fail_after=n;try{f.attack(100);}catch(const std::bad_alloc&){}fail_after=-1;ck(f.mob.is_dying()?f.complete():f.mob.health==4&&f.drops.size()==0,"all or none at allocation failure");if(!f.mob.is_dying())f.attack(100);ck(f.mob.is_dying()&&f.complete(),"retry complete");}
 for(int n=0;n<8;++n){Fixture f;fail_after=n;try{f.drops.spawn_experience({},50);}catch(const std::bad_alloc&){}fail_after=-1;ck(f.points()==0||f.points()==50,"XP batch all or none");}
 #ifndef BASELINE
 {Fixture f;std::function<void()> commit;std::array<Item_Stack,2> loot{{{B::Raw_Fish,2},{B::Leather,3}}};ck(f.drops.prepare_mob_rewards({},loot,30,commit)&&f.drops.size()==0,"stage invisible");fail_after=0;bool success=true;try{commit();commit();}catch(...){success=false;}fail_after=-1;ck(success&&f.complete(),"commit allocation-free and idempotent");}
 #endif
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
