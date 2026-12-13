#include "entities/items/Dropped_Item.h"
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
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);for(auto t:{B::Stone,B::Chest,B::Diamond_Ore}){auto& p=m_properties[static_cast<unsigned>(t)];p.drop_id=-1;p.drop_count=1;p.drop_count_max=1;p.drop_chance=1.f;}}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
int main(){int passed=0,total=0;auto check=[&](bool b,const char* label){++total;passed+=b;if(!b)std::cout<<"FAIL "<<label<<'\n';};
Item_Stack named{B::Stone,12};named.custom_name="unique long container item";named.damage=3;named.enchant_fortune=2;
std::vector<Item_Stack> contents{named,named};
// Fault sweep of the actual loot implementation with a minimal block-commit model.
for(int n=0;n<20;++n){Dropped_Item_Manager m;m.spawn({B::Stone,1},{20,0,0},{});bool block_present=true;bool success=false;fail=n;
#ifdef OLD_ORDER
 try{block_present=false;m.spawn_block_drops({0,0,0},B::Chest,contents);success=true;}catch(const std::bad_alloc&){}
#else
 std::function<void()> commit;try{if(m.prepare_player_drops({0,0,0},B::Chest,true,0,contents,commit)){block_present=false;commit();success=true;}}catch(const std::bad_alloc&){}
#endif
 fail=-1;check(success?(!block_present&&m.size()==4):(block_present&&m.size()==1),"all or nothing");}
#ifndef OLD_ORDER
 Dropped_Item_Manager m;std::function<void()> commit;
 check(m.prepare_player_drops({0,0,0},B::Chest,true,0,contents,commit)&&m.size()==0,"prepare without publication");
 commit={};check(m.size()==0,"cancelled mining publishes nothing");
 check(m.prepare_player_drops({0,0,0},B::Chest,true,0,contents,commit),"prepare retry");
 fail=0;bool ok=true;try{commit();}catch(...){ok=false;}fail=-1;
 check(ok&&m.size()==3,"commit allocation-free");
 check(m.get_items()[1].stack.custom_name==named.custom_name&&m.get_items()[1].stack.count==12&&m.get_items()[1].stack.damage==3&&m.get_items()[1].stack.enchant_fortune==2,"metadata intact");
 commit();check(m.size()==3,"idempotent commit");
 check(m.prepare_player_drops({0,0,0},B::Chest,false,0,contents,commit),"unharvested container");commit();check(m.size()==5,"container contents independent of harvest permission");
 check(m.prepare_player_drops({0,0,0},B::Diamond_Ore,true,0,{},commit),"ore stage");commit();check(m.size()==7&&m.get_items().back().experience==5,"ore and XP");
 check(m.prepare_player_drops({0,0,0},B::Wheat_Crop_3,true,0,{},commit),"mature wheat");commit();check(m.size()==9&&m.get_items()[7].stack.type==B::Wheat&&m.get_items()[8].stack.type==B::Wheat_Seeds,"wheat + seeds");
 check(m.prepare_player_drops({0,0,0},B::Carrot_Crop_0,true,0,{},commit),"immature carrot");commit();check(m.size()==10&&m.get_items().back().stack.type==B::Carrot&&m.get_items().back().stack.count==1,"carrot count");
 Dropped_Item_Manager full;for(int i=0;i<300;++i)full.spawn({B::Stone,1},{float(i),0,0},{});
 commit={};check(full.prepare_player_drops({0,0,0},B::Chest,true,0,contents,commit)&&commit&&full.size()==300,"existing loot does not block mining");commit();check(full.size()==303,"all existing and new drops survive");
 check(full.prepare_player_drops({0,0,0},B::Stone,false,0,{},commit),"no loot allowed even at limit");commit();check(full.size()==303,"zero drops leave item budget untouched");
#endif
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
