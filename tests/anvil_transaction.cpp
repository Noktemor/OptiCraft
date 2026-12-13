// Реальные Inventory, Container_Session и Hopper; только реестр и рецепт — тестовые.
#include "entities/player/Inventory.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Hopper.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <random>
#include "legacy_anvil.inc"

static int fail_after=-1;
void* operator new(std::size_t n) {
    if(fail_after==0)throw std::bad_alloc();
    if(fail_after>0)--fail_after;
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}

Block_Registry::Block_Registry(){m_properties.resize(1024);for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Registered "+std::to_string(i);m_properties[82].name="Iron Pickaxe";m_properties[82].max_durability=100;m_properties[82].tool_type=Tool_Type::Pickaxe;m_properties[841].name="Rift Airfoil";m_properties[841].max_durability=360;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>& grid) const {
    static const Recipe r=[] {Recipe v;v.output_type=Block_Types::Stone;v.output_count=4;return v;}();
    return grid[0].type==Block_Types::Dirt&&!grid[0].is_empty()?&r:nullptr;
}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(Block_Types)const{return nullptr;}
float Smelting_Registry::get_fuel_time(Block_Types)const{return 0;}

using B=Block_Types;
constexpr B tool=static_cast<B>(82);
static bool equal(const Item_Stack&a,const Item_Stack&b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static void xp(Inventory& i,int lv=20){i.set_mode(Game_Mode::Survival);i.add_xp(Inventory::xp_required_for_level(lv));}
static uint64_t shown(Container_Session& s){
#ifdef BASELINE
 return 1;
#else
 return s.remember_anvil_display();
#endif
}
static bool take(Container_Session& s,Inventory& i,bool quick,uint64_t token){
#ifdef BASELINE
 (void)token;return s.take_anvil_output(i,quick);
#else
 return s.take_displayed_anvil_output(i,quick,token);
#endif
}
int main(){(void)Block_Registry::get_instance();int pass=0,total=0;auto ck=[&](bool ok,const char* label){++total;pass+=ok;if(!ok)std::cout<<"FAIL "<<label<<'\n';};
 for(bool quick:{false,true})for(bool creative:{false,true}){
  Inventory i;xp(i);if(creative)i.set_mode(Game_Mode::Creative);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,51};e.slots[0].custom_name="A very long named pickaxe";e.slots[0].enchant_efficiency=2;e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);auto t=shown(s);auto o=s.anvil_offer();auto expected=o.result;ck(o.cost==3&&o.donor_count==3&&expected.damage==0,"repair offer");ck(take(s,i,quick,t)&&e.slots[0].is_empty()&&e.slots[1].count==1&&i.xp_level()==(creative?20:17)&&equal(quick?i.get_hotbar_slot(0):s.get_carried(),expected),"repair commit");ck(!take(s,i,quick,t),"repeat rejected");
 }
 for(int reason=0;reason<5;++reason){Inventory i;xp(i,reason==0?0:20);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);if(reason==1)for(size_t k=0;k<36;++k)*i.get_panel_slot_mutable(k)={B::Dirt,64};if(reason==2){*i.get_panel_slot_mutable(0)={B::Dirt,1};s.click_slot(2,i);}if(reason==3)e.slots[1].count=65;if(reason==4)e.slots[0].damage=-1,s.set_anvil_name("new");auto a=e.slots[0],b=e.slots[1],c=s.get_carried();auto old=i.serialize();auto t=shown(s);ck(!take(s,i,reason==1,t)&&equal(a,e.slots[0])&&equal(b,e.slots[1])&&equal(c,s.get_carried())&&old==i.serialize(),"reject no mutation");}
 for(int change=0;change<7;++change){Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);s.set_anvil_name("Original");auto token=shown(s);if(change==0)e.slots[0].damage=75;if(change==1)e.slots[1].count=3;if(change==2)e.slots[0].custom_name="Changed";if(change==3)e.slots[0].enchant_efficiency=2;if(change==4)s.set_anvil_name("Changed");if(change==5){s.close(i);s.open(e);}if(change==6){s.click_slot(0,i);s.click_slot(0,i);}auto a=e.slots[0],b=e.slots[1];auto old=i.serialize();ck(!take(s,i,true,token)&&equal(a,e.slots[0])&&equal(b,e.slots[1])&&i.serialize()==old,"stale shown offer rejected");auto next=shown(s);ck(take(s,i,true,next),"fresh shown offer accepted");}
 {Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,0};e.slots[1]={B::Enchanted_Book,1};e.slots[1].enchant_efficiency=2;e.slots[0].enchant_efficiency=2;Container_Session s;s.open(e);s.set_anvil_name(" New name ");auto t=shown(s);auto o=s.anvil_offer();ck(o.cost==4&&o.donor_count==1&&o.result.enchant_efficiency==3&&o.result.custom_name=="New name","merge and rename");ck(take(s,i,false,t)&&i.xp_level()==16&&s.get_carried().enchant_efficiency==3&&e.slots[1].is_empty(),"merge commit");}
 for(bool quick:{false,true})for(int f=0;f<16;++f){Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[0].custom_name="A very long named pickaxe";e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);s.set_anvil_name("A different named tool");auto t=shown(s);auto a=e.slots[0],b=e.slots[1];auto old=i.serialize();auto expected=s.anvil_offer().result;bool ok=false,threw=false;fail_after=f;try{ok=take(s,i,quick,t);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;ck(!threw&&(ok?(e.slots[0].is_empty()&&e.slots[1].count==2&&i.xp_level()==17&&equal(quick?i.get_hotbar_slot(0):s.get_carried(),expected)):(equal(e.slots[0],a)&&equal(e.slots[1],b)&&i.serialize()==old&&s.get_carried().is_empty()&&s.anvil_name().has_value())),"allocation failure or exact commit");}
#ifndef BASELINE
 {Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={B::Rift_Airfoil,1,300};e.slots[1]={B::Rift_Crystal,2};Container_Session s;s.open(e);auto o=s.anvil_offer();auto t=shown(s);ck(o.cost==2&&o.donor_count==2&&o.result.damage==120,"rift airfoil repair preview");ck(take(s,i,true,t)&&i.xp_level()==18&&equal(i.get_hotbar_slot(0),o.result)&&e.slots[1].is_empty(),"rift airfoil repair consumes crystals and XP");
  ck(Anvil::offer({B::Rift_Airfoil,1,300},{B::Leather,2}).result.is_empty(),"rift airfoil rejects unrelated material");}
#endif
 // Existing repair/rename/merge balance on legal stacks.
 std::mt19937 rng(20261210);for(int k=0;k<2000;++k){Item_Stack a{tool,1,int(rng()%100)},b{};a.enchant_efficiency=rng()%6;a.enchant_durability=rng()%4;switch(rng()%4){case 0:b={B::Iron_Ingot,int(1+rng()%64)};break;case 1:b={tool,1,int(rng()%100)};b.enchant_efficiency=rng()%6;break;case 2:b={B::Enchanted_Book,1};b.enchant_efficiency=rng()%6;break;default:break;}std::optional<std::string> name;if(rng()%2)name="A renamed item";auto o=Anvil::offer(a,b,name);auto l=Legacy_Anvil::offer(a,b,name);ck(equal(o.result,l.result)&&o.cost==l.cost&&o.donor_count==l.donor_count,"differential valid offer");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
