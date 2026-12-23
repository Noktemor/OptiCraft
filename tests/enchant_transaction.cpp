#include "world/enchanting/Enchanting.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/storage/World_File.h"
#include "input/Simulation_Ui_Action_Inbox.h"
#include <iostream>
#include <random>
#include <new>
#include <cstdlib>
#include <chrono>
#include <fstream>
#include <vector>
#include <filesystem>
#include "legacy_enchant.inc"
using B=Block_Types;
using namespace Enchanting;
static int fail_after=-1;static size_t allocations=0;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;++allocations;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
Block_Registry::Block_Registry(){m_properties.resize(1024);for(size_t i=1;i<m_properties.size();++i){m_properties[i].name="Registered item "+std::to_string(i);m_properties[i].show_in_creative=true;}m_properties[82].max_durability=100;m_properties[82].tool_type=Tool_Type::Pickaxe;m_properties[83].max_durability=100;m_properties[83].tool_type=Tool_Type::Sword;m_properties[102].max_durability=100;m_properties[102].armor_slot=Armor_Slot::Head;m_properties[105].max_durability=100;m_properties[105].armor_slot=Armor_Slot::Feet;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
static bool same(const Item_Stack&a,const Item_Stack&b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static bool buy(Item_Stack& a,Item_Stack& b,Inventory& inv,int tier,uint32_t& seed,int index,uint32_t expected_seed,const Offer& expected,bool sound_fails=false){
#ifdef BASELINE
 // Previous Game::apply_container_click purchase body, with simulated audio failure.
 if(index<0||index>=3)return false;auto o=offers(a,tier,seed)[index];bool creative=inv.get_mode()==Game_Mode::Creative;
 if(!o.available||(!creative&&(inv.xp_level()<o.required_level||b.type!=B::Lapis_Lazuli||b.count<o.lapis_cost)))return false;
 if(!apply(a,o.kind,o.level))return false;
 if(!creative){b.count-=o.lapis_cost;if(b.count==0)b={};inv.spend_levels(o.xp_cost);}
 if(sound_fails)throw std::bad_alloc();seed=seed*1664525u+1013904223u;return true;
#else
 const auto accepted=purchase(a,b,inv,tier,seed,index,expected_seed,expected);
 if(accepted)try{if(sound_fails)throw std::bad_alloc();}catch(...){}
 return accepted.has_value();
#endif
}
static bool equivalent(const Offer&a,const Legacy_Enchanting::Offer&b){return static_cast<int>(a.kind)==static_cast<int>(b.kind)&&a.level==b.level&&a.required_level==b.required_level&&a.xp_cost==b.xp_cost&&a.lapis_cost==b.lapis_cost&&a.available==b.available;}
int main(int argc,char** argv){(void)Block_Registry::get_instance();int total=0,pass=0;auto ck=[&](bool b,const char* msg){++total;pass+=b;if(!b&&total<50)std::cout<<"FAIL "<<msg<<'\n';};
 // Exact levels for all ordinary XP boundaries, including fractional progress near 100%.
 for(int lv=1;lv<=100;++lv)for(int cost=1;cost<=std::min(lv,3);++cost){int base=Inventory::xp_required_for_level(lv),span=Inventory::xp_required_for_level(lv+1)-base;for(int progress:{0,span/2,span-1}){Inventory inv;inv.add_xp(base+progress);int dest=Inventory::xp_required_for_level(lv-cost),ds=Inventory::xp_required_for_level(lv-cost+1)-dest;ck(inv.spend_levels(cost)&&inv.xp_level()==lv-cost&&inv.total_xp()==dest+int(int64_t(progress)*ds/span),"exact XP cost and fractional progress");}}
 {Inventory inv;inv.add_xp(15);auto xp=inv.total_xp();ck(!inv.spend_levels(-1)&&inv.total_xp()==xp,"negative cost");ck(!inv.spend_levels(2)&&inv.total_xp()==xp,"insufficient levels");ck(inv.spend_levels(0)&&inv.total_xp()==xp,"zero cost");}
 {Inventory inv;inv.add_xp(2000000000);ck(inv.xp_level()==10000&&inv.spend_levels(1)&&inv.xp_level()==9999,"saturated XP level");}
 {Item_Stack book{B::Book,1},bad{static_cast<B>(82),2};ck(!apply(book,static_cast<Kind>(255),1)&&book.type==B::Book,"invalid kind");book={B::Book,1};ck(!apply(book,Kind::Unbreaking,0)&&book.type==B::Book,"zero enchant level");ck(!offers(bad,4,5)[0].available,"malformed tool stack");}
 for(int tier=1;tier<=4;++tier)for(int index=0;index<3;++index){Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(50));Item_Stack item{B::Book,1},lapis{B::Lapis_Lazuli,3};item.custom_name="An elaborate named book";lapis.custom_name="A special blue material";uint32_t seed=9;const auto o=offers(item,tier,seed)[index];const auto name=item.custom_name;ck(buy(item,lapis,inv,tier,seed,index,9,o)&&item.type==B::Enchanted_Book&&level(item,o.kind)==o.level&&item.custom_name==name&&inv.xp_level()==50-o.xp_cost&&lapis.count==3-o.lapis_cost&&seed==9u*1664525u+1013904223u,"real purchase across four tiers");}
 for(int reason=0;reason<7;++reason){Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(reason==0?0:50));Item_Stack a{B::Book,1},b{B::Lapis_Lazuli,3};if(reason==1)b.count=0;if(reason==2)b.type=B::Stone;uint32_t seed=19;auto o=offers(a,4,seed)[0];if(reason==3)o.level+=1;if(reason==4)o.available=false;int tier=reason==5?0:4,index=reason==6?3:0;auto old=a,oldb=b;auto xp=inv.total_xp();ck(!buy(a,b,inv,tier,seed,index,19,o)&&same(a,old)&&same(b,oldb)&&inv.total_xp()==xp&&seed==19,"rejected purchase changes nothing");}
 {Inventory inv;inv.set_mode(Game_Mode::Creative);Item_Stack a{B::Book,1},b{};uint32_t seed=17;auto o=offers(a,4,seed)[0];ck(buy(a,b,inv,4,seed,0,17,o)&&b.is_empty()&&inv.total_xp()==0,"creative free purchase");auto old=a;auto xp=inv.total_xp();auto new_seed=seed;ck(!buy(a,b,inv,4,seed,0,17,o)&&same(a,old)&&xp==inv.total_xp()&&seed==new_seed,"duplicate old click rejected");}
 {Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(50));Item_Stack a{B::Book,1},b{B::Lapis_Lazuli,3};uint32_t seed=17;auto o=offers(a,4,seed)[0];bool ok=false;try{ok=buy(a,b,inv,4,seed,0,17,o,true);}catch(...){}ck(ok&&a.type==B::Enchanted_Book&&b.count==2&&inv.xp_level()==49&&seed!=17,"sound failure cannot hide completed purchase");}
 {Inventory inv;inv.set_mode(Game_Mode::Creative);Item_Stack a{B::Book,1},b{};a.custom_name="An item name too long for SSO";uint32_t seed=17;auto o=offers(a,4,seed)[0];bool ok=false;size_t before=allocations;fail_after=0;try{ok=buy(a,b,inv,4,seed,0,17,o);}catch(...){}fail_after=-1;ck(ok&&allocations==before&&a.type==B::Enchanted_Book,"purchase has no dynamic allocations");}
 // Offers on unaffected items retain their seeded legacy results. When the new
 // enchantment is eligible, the expanded catalog changes this specific distribution.
 std::mt19937 gen(20261210);const B ids[]={B::Book,B::Enchanted_Book,static_cast<B>(82),static_cast<B>(83),B::Iron_Boots,B::Iron_Helmet,B::Stone};
 for(int k=0;k<3000;++k){Item_Stack a{ids[gen()%std::size(ids)],1};a.damage=gen()%100;a.enchant_durability=gen()%4;a.enchant_efficiency=gen()%6;a.enchant_fortune=gen()%4;a.enchant_sharpness=gen()%6;a.enchant_protection=gen()%6;a.enchant_looting=gen()%4;a.enchant_feather_falling=gen()%5;int tier=1+gen()%4;auto seed=gen();auto x=offers(a,tier,seed);auto y=Legacy_Enchanting::offers(a,tier,seed);bool ok=true;
#ifndef BASELINE
  if(supports(Kind::Silk_Touch,a)||supports(Kind::Deep_Breath,a)){
   ok=x==offers(a,tier,seed);
   for(const auto& o:x)if(o.available)ok&=supports(o.kind,a)&&o.level<=maximum(o.kind)&&o.level>level(a,o.kind);
   ck(ok,"expanded catalog remains deterministic and valid");
   continue;
  }
#endif
  for(int i=0;i<3;++i)ok&=equivalent(x[i],y[i]);ck(ok,"differential offer generation for unchanged catalog");}
 // Real World_File read/write round-trip; default for old worlds.
 std::filesystem::path p=argv[1];World_File f(p);World_Settings w;w.name="test";
#ifndef BASELINE
 for(uint32_t seed:{0u,1u,0x5A19F37Bu,0xffffffffu,0x87654321u}){w.enchant_seed=seed;World_Settings read;ck(f.save(w)&&f.load(read)&&read.enchant_seed==seed,"seed serialization exact uint32");}
 {std::ofstream(p)<<"{\"name\":\"old\"}";World_Settings read;read.enchant_seed=123;ck(f.load(read)&&read.enchant_seed==0x5A19F37Bu,"legacy save default");}
#else
 for(uint32_t seed:{0u,1u,0x5A19F37Bu,0xffffffffu,0x87654321u}){World_Settings read;ck(f.save(w)&&f.load(read)&&seed==0x5A19F37Bu,"legacy seed reset on load");}
 {std::ofstream(p)<<"{\"name\":\"old\"}";World_Settings read;ck(f.load(read),"legacy save default");}
#endif
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';
 Item_Stack a{B::Book,1};constexpr int runs=100000;uint64_t sum=0;auto t0=std::chrono::steady_clock::now();size_t before=allocations;for(int i=0;i<runs;++i){auto x=offers(a,4,i);sum+=x[0].level+x[1].level+x[2].level;}auto t1=std::chrono::steady_clock::now();std::cout<<"BENCH "<<runs<<" previews "<<std::chrono::duration<double,std::milli>(t1-t0).count()<<" ms, "<<allocations-before<<" allocations, checksum="<<sum<<'\n';return pass!=total;
}
