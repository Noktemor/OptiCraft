#include "world/blocks/Block_Interaction.h"
#include "physics/Falling_Blocks.h"
#include "entities/items/Dropped_Item.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
static long fail=-1;
void* operator new(std::size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);for(auto t:{B::Stone,B::Lever,B::Copper_Wire,B::Repeater}){auto& p=m_properties[static_cast<unsigned>(t)];p.drop_id=-1;p.drop_count=1;p.drop_count_max=1;p.drop_chance=1.f;}}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
int main(int argc,char**){int passed=0,total=0;auto check=[&](bool b,const char* label){++total;passed+=b;if(!b&&argc==1)std::cout<<"FAIL "<<label<<'\n';};
 (void)Block_Registry::get_instance();
 // Same fault points and actual Dropped_Item_Manager for both orders.
 for(int n=0;n<50;++n){
    Dropped_Item_Manager items;bool present=true;bool accepted=false;
    fail=n;
#ifdef OLD_ORDER
    try{present=false;items.spawn_block_drops({1,2,3},B::Lever,{});accepted=true;}catch(const std::bad_alloc&){}
#else
    try{accepted=Broken_Block_Effects::remove_mount(true,
       [&](auto& publish){return items.prepare_piston_drops({{{1,2,3},B::Lever}},publish);},
       []{return true;},[&]{present=false;return true;});}catch(const std::bad_alloc&){}
#endif
    fail=-1;check(accepted?(!present&&items.size()==1):(present&&items.size()==0),"atomic secondary drop");
 }
 std::cout<<"COMPARE "<<passed<<'/'<<total<<'\n';
#ifdef OLD_ORDER
 return 0;
#else
 for(unsigned stop=0;stop<Broken_Block_Effects::phase_count;++stop)for(bool exception:{false,true}){
    std::vector<Broken_Block_Event> events(2);std::array<int,10> phases{};bool blocked=true;unsigned second=0;
    auto apply=[&](Broken_Block_Event& e){return Broken_Block_Effects::resume(e.effects_cursor,[&](unsigned p){
       if(&e==&events[1]){++second;return true;}
       if(p==stop&&blocked){if(exception)throw std::bad_alloc();return false;}
       ++phases[p];return true;});};
    check(!Broken_Block_Effects::drain(events,apply)&&events.size()==2&&events[0].effects_cursor==stop&&second==0,"failure retains both events");
    blocked=false;check(Broken_Block_Effects::drain(events,apply)&&events.empty()&&second==10,"retry drains FIFO");
    bool once=true;for(int n:phases)once&=n==1;check(once,"completed phases not replayed");
 }
 {std::vector<Broken_Block_Event> events(3);events[1].position.x=7;events[2].position.x=8;
 auto apply=[](Broken_Block_Event& e){if(e.position.x==7){e.effects_cursor=5;return false;}return true;};
 check(!Broken_Block_Effects::drain(events,apply)&&events.size()==2&&events[0].position.x==7&&events[0].effects_cursor==5&&events[1].position.x==8,"only completed prefix erased");}
 for(bool drops:{false,true})for(int reject=0;reject<3;++reject){
    Dropped_Item_Manager items;bool present=true;int prepared=0,notified=0,edited=0;
    auto result=Broken_Block_Effects::remove_mount(drops,[&](auto& publish){++prepared;if(reject==0)return false;return items.prepare_piston_drops({{{1,2,3},B::Copper_Wire}},publish);},[&]{++notified;return reject!=1;},[&]{++edited;if(reject==2)return false;present=false;return true;});
    check(result==(!drops&&reject==0),"rejected phases or creative success");
    check(present==!result&&items.size()==0&&prepared==int(drops)&&notified==int(!drops||reject!=0)&&edited==int((!drops||reject!=0)&&reject!=1),"no loot on failed edit or creative");
 }
 {Dropped_Item_Manager items;bool present=true;
  bool ok=Broken_Block_Effects::remove_mount(true,[&](auto& publish){return items.prepare_piston_drops({{{1,2,3},B::Repeater}},publish);},[]{return true;},[&]{present=false;fail=0;return true;});fail=-1;
  check(ok&&!present&&items.size()==1&&items.get_items()[0].stack.type==B::Repeater,"publication alloc-free and canonical drop");}
 // Real falling queue: full must be observable and existing keys must be
 // acknowledged even when there is no free capacity.
 {Falling_Blocks falling;for(size_t i=0;i<Falling_Blocks::kMaxQueued/2;++i)falling.try_notify({int(i),0,0});
 check(falling.pending()==Falling_Blocks::kMaxQueued,"queue saturated");
 check(falling.try_notify({0,0,0}),"duplicate acknowledged while full");
 check(!falling.try_notify({-1,0,0}),"new key rejected while full");
 falling.tick({0,0,0},[](glm::ivec3)->std::optional<Falling_Blocks::Cell>{return std::nullopt;},[](auto...){return false;});
 check(falling.try_notify({-1,0,0}),"retry accepted after bounded drain");}
 for(int n=0;n<10;++n){Falling_Blocks falling;fail=n;try{falling.try_notify({2,0,2});}catch(const std::bad_alloc&){}fail=-1;
 check(falling.try_notify({2,0,2})&&falling.pending()==2,"falling queue admission rollback/retry");}
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
#endif
}
