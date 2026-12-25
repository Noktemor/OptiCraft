#include "entities/items/Dropped_Item_Merge.h"
#include "item_merge_reference.inc"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <random>
static long fail=-1, allocations=0;
void* operator new(std::size_t n){++allocations;if(fail==0){fail=-1;throw std::bad_alloc{};}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc{};}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[static_cast<unsigned>(B::Arrow)].max_durability=1;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
static bool equal(const Dropped_Item& a,const Dropped_Item& b){
 return Item_Stack_Transfer::same(a.stack,b.stack)&&a.stack.count==b.stack.count&&a.position==b.position&&a.velocity==b.velocity&&a.age==b.age&&a.pickup_delay==b.pickup_delay&&a.phase==b.phase&&a.experience==b.experience&&a.on_ground==b.on_ground&&a.recovery==b.recovery&&a.thrown==b.thrown&&a.shattered==b.shattered&&a.collecting==b.collecting&&a.rest_instance==b.rest_instance&&a.rest_blocks_version==b.rest_blocks_version;
}
static bool equal(const std::vector<Dropped_Item>& a,const std::vector<Dropped_Item>& b){return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](auto& x,auto& y){return equal(x,y);});}
static Dropped_Item make(int i){Dropped_Item d;d.stack={B::Stone,1};d.position={.1f,.2f,.3f};d.age=float(i%37);d.pickup_delay=float(i%11)*.1f;d.velocity={float(i%3),0.f,0.f};d.phase=float(i);return d;}
int main(int argc,char**){int passed=0,total=0;auto check=[&](bool b,const char* s){++total;passed+=b;if(!b)std::cout<<"FAIL "<<s<<'\n';};
 auto resident=[](glm::vec3){return true;};(void)max_stack_for(B::Stone);
 auto compare=[&](const auto& source,auto predicate){auto a=source,b=source;Dropped_Item_Merge_Reference::merge(a,predicate);Dropped_Item_Merge::merge(b,predicate);check(equal(a,b),"exact reference equality");};
 std::mt19937 rng(20261210);
 for(int scene=0;scene<1000;++scene){std::vector<Dropped_Item> input;int n=1+rng()%250;for(int i=0;i<n;++i){auto d=make(i);auto& s=d.stack;s.type=(rng()%9==0)?B::Arrow:B::Stone;s.count=1+rng()%64;s.damage=rng()%3;s.enchant_fortune=rng()%3;s.custom_name=std::to_string(rng()%5);if(scene%3==0){s.damage=0;s.enchant_fortune=0;s.custom_name.clear();}if(scene%4!=0)d.position={float(int(rng()%41)-20)*.1f,float(int(rng()%41)-20)*.1f,float(int(rng()%41)-20)*.1f};d.collecting=rng()%29==0;d.thrown=rng()%31==0;d.shattered=rng()%37==0;d.experience=rng()%41==0?1:0;if(rng()%43==0)d.recovery=Arrow_Recovery::No_Item;input.push_back(std::move(d));}compare(input,[scene](glm::vec3 p){return scene%2==0||p.x>=-.5f;});}
 {
  auto a=make(0),b=make(1);a.stack.count=60;b.stack.count=10;a.age=19;b.age=2;a.pickup_delay=.1f;b.pickup_delay=4.f;
  std::vector<Dropped_Item> v{a,b};Dropped_Item_Merge::merge(v,resident);
  check(v.size()==2&&v[0].stack.count==64&&v[1].stack.count==6&&v[0].age==2&&v[0].pickup_delay==4&&v[1].pickup_delay==4,"partial merge keeps restrictive delay and youngest age");
  a=make(0);b=make(1);a.pickup_delay=5;b.pickup_delay=0;v={a,b};Dropped_Item_Merge::merge(v,resident);
  check(v.size()==1&&v[0].stack.count==2&&v[0].pickup_delay==5,"complete merge cannot shorten delay");
  b.recovery=Arrow_Recovery::No_Item;v={a,b};Dropped_Item_Merge::merge(v,resident);
  check(v.size()==2&&v[1].recovery==Arrow_Recovery::No_Item,"unrecoverable projectile never merges into inventory loot");
 }
 // Every metadata field prevents merging independently.
 for(int f=0;f<10;++f){auto a=make(0),b=make(1);switch(f){case 0:b.stack.type=B::Chest;break;case 1:b.stack.damage=1;break;case 2:b.stack.custom_name="different";break;case 3:b.stack.enchant_durability=1;break;case 4:b.stack.enchant_efficiency=1;break;case 5:b.stack.enchant_fortune=1;break;case 6:b.stack.enchant_sharpness=1;break;case 7:b.stack.enchant_protection=1;break;case 8:b.stack.enchant_looting=1;break;case 9:b.stack.enchant_feather_falling=1;break;}std::vector<Dropped_Item> v{a,b};Dropped_Item_Merge::merge(v,resident);check(v.size()==2&&v[0].stack.count==1&&v[1].stack.count==1,"metadata separation");}
 std::vector<Dropped_Item> fault;for(int i=0;i<100;++i){auto d=make(i);d.stack.custom_name=std::string(40,'a'+i%7);fault.push_back(std::move(d));}auto expected=fault;Dropped_Item_Merge_Reference::merge(expected,resident);auto v=fault;allocations=0;Dropped_Item_Merge::merge(v,resident);auto count=allocations;check(equal(v,expected),"fault fixture no fault");for(long j=0;j<count;++j){v=fault;fail=j;Dropped_Item_Merge::merge(v,resident);fail=-1;check(equal(v,fault),"allocation failure leaves vector unchanged");}
 for(int mode=0;mode<5;++mode){std::vector<Dropped_Item> input;for(int i=0;i<12000;++i){auto d=make(i);if(mode==1)d.stack.custom_name="unique-"+std::to_string(i);if(mode==2)d.stack.custom_name="group-"+std::to_string(i%64);if(mode==3)d.position={float(i)*2.f,0.f,0.f};if(mode==4)d.position={i%2?1.9f:.1f,.2f,.3f};input.push_back(std::move(d));}compare(input,resident);if(argc>1){std::vector<double> old,newer;for(int r=0;r<5;++r){auto a=input,b=input;auto t=std::chrono::steady_clock::now();Dropped_Item_Merge_Reference::merge(a,resident);auto mid=std::chrono::steady_clock::now();Dropped_Item_Merge::merge(b,resident);auto end=std::chrono::steady_clock::now();old.push_back(std::chrono::duration<double,std::milli>(mid-t).count());newer.push_back(std::chrono::duration<double,std::milli>(end-mid).count());}std::sort(old.begin(),old.end());std::sort(newer.begin(),newer.end());std::cout<<"BENCH mode="<<mode<<" old_ms="<<old[2]<<" new_ms="<<newer[2]<<" speedup="<<old[2]/newer[2]<<'\n';}}
 std::cout<<"PASS "<<passed<<'/'<<total<<" (allocation sites "<<count<<")\n";return passed!=total;}
