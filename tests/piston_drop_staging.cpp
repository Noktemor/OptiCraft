#include "entities/items/Dropped_Item.h"
#include "world/logic/Piston_Entities.h"
#include <cstdlib>
#include <iostream>
#include <new>
static bool fail_alloc=false;
void* operator new(std::size_t n){if(fail_alloc)throw std::bad_alloc();if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
Block_Registry::Block_Registry(){m_properties.resize(1024);auto& p=m_properties[static_cast<unsigned>(Block_Types::Stone)];p.drop_id=-1;p.drop_count=1;p.drop_count_max=1;p.drop_chance=1.f;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
int main(){
 int passed=0,total=0;
 const auto check=[&](bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 Dropped_Item_Manager manager;
 manager.spawn({Block_Types::Stone,1},{.5f,.1f,.5f},{0,0,0});
 const std::vector<std::pair<glm::ivec3,Block_Types>> blocks{{{8,0,0},Block_Types::Stone},{{9,0,0},Block_Types::Stone}};
 std::function<void()> commit;
 fail_alloc=true;const bool rejected=manager.prepare_piston_drops(blocks,commit);fail_alloc=false;
 check(!rejected&&!commit&&manager.size()==1,"allocation failure leaves live items unchanged");
 check(manager.prepare_piston_drops(blocks,commit)&&manager.size()==1,"staging does not publish drops");
 commit={};check(manager.size()==1,"cancelled staging produces no drops");
 check(manager.prepare_piston_drops(blocks,commit),"prepare second batch");
 Piston_Entities::Transaction tx({{{0,0,0},false}},{1,0,0},[](glm::ivec3){return false;});
 manager.stage_piston_entities(tx);const auto old=manager.get_items()[0].position;
 bool committed=true;fail_alloc=true;try{tx.commit();commit();}catch(...){committed=false;}fail_alloc=false;
 check(committed&&manager.size()==3,"entity and loot commit with all allocations forbidden");
 check(manager.get_items()[0].position.x>old.x,"existing item displacement survived reservation");
 check(manager.get_items()[1].stack.type==Block_Types::Stone&&manager.get_items()[2].stack.type==Block_Types::Stone,"both staged drops published");
 commit();check(manager.size()==3,"repeated commit does not duplicate loot");

 {
  using namespace Piston_Entities;
  const glm::ivec3 src{10,20,30};
  const auto feet=feet_box({10.5f,21.f,30.5f},.3f,1.8f);
  const auto air=feet_box({10.5f,21.07f,30.5f},.3f,1.8f);
  const auto dest=feet_box({11.5f,21.f,30.5f},.3f,1.8f);
  const Sweep resin({{src,false,true}},{1,0,0}),reverse({{{11,20,30},false,true}},{-1,0,0});
  const Sweep slime({{src,true,false}},{1,0,0}),vertical({{src,false,true}},{0,-1,0});
  const auto carry=resin.displacement(feet);
  check(carry.delta==glm::vec3(1,0,0)&&!carry.slime,"amber resin carries a standing body without bounce");
  check(reverse.displacement(dest).delta==glm::vec3(-1,0,0),"horizontal pull also carries from current support");
  check(slime.displacement(feet).delta==glm::vec3(0),"horizontal slime doesn't carry an entity on top");
  check(resin.displacement(air).delta==glm::vec3(0)&&resin.displacement(dest).delta==glm::vec3(0),
        "airborne bodies and destination-only contact aren't carried");
  check(vertical.displacement(feet).delta==glm::vec3(0),"vertical resin motion does not pull a top rider");
  Transaction rollback({{src,false,true}},{1,0,0},[](glm::ivec3 p){return p==glm::ivec3(11,21,30);});
  bool body_moved=false;
  check(!rollback.consider(feet,[&](Push){body_moved=true;}),"body obstruction rejects uncertain destination");
  rollback.commit();
  check(!body_moved,"rejected carry never moves the body");
 }

 {
  using B=Block_Types;
  const std::array<Item_Stack,2> batch{{{B::Cake,1},{B::Iron_Bucket,3}}};
  const auto before=manager.size();
  std::function<void()> publish;
  fail_alloc=true;const bool rejected=manager.prepare_stack_batch(batch,{2,3,4},{0,1,0},.5f,publish);fail_alloc=false;
  check(!rejected&&!publish&&manager.size()==before,"assembler spill rejects atomically if batch allocation fails");
  check(manager.prepare_stack_batch(batch,{2,3,4},{0,1,0},.5f,publish)&&manager.size()==before,
        "cake and buckets pre-reserve whole spill before commit");
  bool no_alloc=true;fail_alloc=true;
  try{publish();publish();}catch(...){no_alloc=false;}
  fail_alloc=false;
  check(no_alloc&&manager.size()==before+2&&manager.get_items()[before].stack.type==B::Cake&&
        manager.get_items()[before+1].stack.type==B::Iron_Bucket&&manager.get_items()[before+1].stack.count==3,
        "batch spills once with exact cake and bucket counts and no publication allocations");
 }
 std::cout<<"RESULT_DROPS "<<passed<<"/"<<total<<'\n';return passed==total?0:1;
}
