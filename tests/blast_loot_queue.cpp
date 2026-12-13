#include "entities/items/Dropped_Item.h"
#include "physics/Tnt_Queue.h"
#include <cstdlib>
#include <iostream>
#include <new>
static long fail=-1;
void* operator new(std::size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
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
 int passed=0,total=0;auto check=[&](bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 using B=Block_Types;using Loot=Dropped_Item_Manager::Blast_Loot;
 Dropped_Item_Manager m; m.spawn({B::Stone,1},{.5f,.1f,.5f},{});m.spawn({B::Stone,2},{20,0,0},{});
 Item_Stack named{B::Stone,3};named.custom_name="unique container item";
 std::vector<Loot> loot{{{0,0,0},B::Stone,{named}},{{1,0,0},B::Stone,{}}};std::function<void()> commit;
 fail=0;bool ok=m.prepare_blast_drops(loot,{.5f,.5f,.5f},4,commit);fail=-1;
 check(!ok&&!commit&&m.size()==2,"allocation failure leaves existing items unchanged");
 check(m.prepare_blast_drops(loot,{.5f,.5f,.5f},4,commit)&&m.size()==2,"stage loot without publishing or destroying existing items");
 commit={};check(m.size()==2,"cancelled blast changes no items");
 check(m.prepare_blast_drops(loot,{.5f,.5f,.5f},4,commit),"prepare second attempt");
 fail=0;try{commit();ok=true;}catch(...){ok=false;}fail=-1;
 check(ok&&m.size()==4,"commit requires no allocation; old in-range item destroyed, 3 new stacks survive");
 check(m.get_items()[0].stack.count==2&&m.get_items()[2].stack.custom_name==named.custom_name,"outside item and exact container stack preserved");
 commit();check(m.size()==4,"duplicate commit does not destroy newly created drops");
 check(m.prepare_blast_drops({}, {.5f,.5f,.5f},4,commit),"prepare subsequent blast");commit();
 check(m.size()==1&&m.get_items()[0].stack.count==2,"subsequent blast destroys fresh drops but leaves far item");
 for(int n=0;n<12;++n){Dropped_Item_Manager x;x.spawn({B::Stone,1},{.5f,.1f,.5f},{});std::function<void()> op;fail=n;bool prepared=x.prepare_blast_drops(loot,{.5f,.5f,.5f},4,op);fail=-1;check(x.size()==1,"staging fault sweep leaves existing item untouched");if(prepared){op();check(x.size()==3,"successful staged commit produces exact loot");}}
 Tnt_Queue q;glm::ivec3 a{0,0,0},b{1,0,0},c{2,0,0};auto ready=[](auto){return Tnt_Queue::State::Ready;};
 for(int n=0;n<2;++n){fail=n;try{q.arm(a,0,1);}catch(const std::bad_alloc&){}fail=-1;check(!q.contains(a)&&q.size()==0,"arm failure rolls back both structures");}
 check(q.arm(a,0,1)&&!q.arm(a,0,1),"retry and duplicate suppression");
 check(q.step(1,ready,[](auto){return false;})==0&&q.contains(a)&&q.size()==1,"rejected blast retains charge and fuse");
 check(q.step(2,ready,[&](auto){q.arm(b,2,3);return true;})==1&&!q.contains(a)&&q.contains(b),"successful blast schedules chain exactly once");
 check(q.step(4,ready,[](auto){return true;})==0&&q.contains(b),"chain fuse preserved");
 fail=0;try{ok=q.step(5,ready,[](auto){return false;},[&](auto){return c;})==0;}catch(...){ok=false;}fail=-1;
 check(ok&&q.contains(c)&&!q.contains(b),"movement and rejection do not allocate or lose fuse");
 check(q.step(6,ready,[](auto){return true;})==1&&q.size()==0,"successful retry consumes charge once");
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
