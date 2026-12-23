// Реальные Inventory, Container_Session и Hopper; только реестр и рецепт — тестовые.
#include "entities/player/Inventory.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Hopper.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <random>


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
static uint64_t shown(Container_Session& s){return s.remember_anvil_display();}
static bool take(Container_Session& s,Inventory& i,bool quick,uint64_t token){return s.take_displayed_anvil_output(i,quick,token);}
int main(){(void)Block_Registry::get_instance();int pass=0,total=0;auto ck=[&](bool ok,const char* label){++total;pass+=ok;if(!ok)std::cout<<"FAIL "<<label<<'\n';};
 for(bool quick:{false,true})for(bool creative:{false,true}){
  Inventory i;xp(i);if(creative)i.set_mode(Game_Mode::Creative);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,51};e.slots[0].custom_name="A very long named pickaxe";e.slots[0].enchant_efficiency=2;e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);auto t=shown(s);auto o=s.anvil_offer();auto expected=o.result;ck(o.cost==3&&o.donor_count==3&&expected.damage==0&&expected.anvil_work==1,"repair offer");ck(take(s,i,quick,t)&&e.slots[0].is_empty()&&e.slots[1].count==1&&i.xp_level()==(creative?20:17)&&equal(quick?i.get_hotbar_slot(0):s.get_carried(),expected),"repair commit");ck(!take(s,i,quick,t),"repeat rejected");
 }
 for(int reason=0;reason<5;++reason){Inventory i;xp(i,reason==0?0:20);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);if(reason==1)for(size_t k=0;k<36;++k)*i.get_panel_slot_mutable(k)={B::Dirt,64};if(reason==2){*i.get_panel_slot_mutable(0)={B::Dirt,1};s.click_slot(2,i);}if(reason==3)e.slots[1].count=65;if(reason==4)e.slots[0].damage=-1,s.set_anvil_name("new");auto a=e.slots[0],b=e.slots[1],c=s.get_carried();auto old=i.serialize();auto t=shown(s);ck(!take(s,i,reason==1,t)&&equal(a,e.slots[0])&&equal(b,e.slots[1])&&equal(c,s.get_carried())&&old==i.serialize(),"reject no mutation");}
 for(int change=0;change<9;++change){Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[1]={B::Iron_Ingot,4};if(change==8){e.slots[1]={B::Enchanted_Book,1};e.slots[1].enchant_efficiency=1;}Container_Session s;s.open(e);s.set_anvil_name("Original");auto token=shown(s);if(change==0)e.slots[0].damage=75;if(change==1)e.slots[1].count=3;if(change==2)e.slots[0].custom_name="Changed";if(change==3)e.slots[0].enchant_efficiency=2;if(change==4)s.set_anvil_name("Changed");if(change==5){s.close(i);s.open(e);}if(change==6){s.click_slot(0,i);s.click_slot(0,i);}if(change==7)e.slots[0].anvil_work=1;if(change==8)e.slots[1].anvil_work=1;auto a=e.slots[0],b=e.slots[1];auto old=i.serialize();ck(!take(s,i,true,token)&&equal(a,e.slots[0])&&equal(b,e.slots[1])&&i.serialize()==old,"stale shown offer rejected");auto next=shown(s);ck(take(s,i,true,next),"fresh shown offer accepted");}
 {Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,0};e.slots[1]={B::Enchanted_Book,1};e.slots[1].enchant_efficiency=2;e.slots[0].enchant_efficiency=2;Container_Session s;s.open(e);s.set_anvil_name(" New name ");auto t=shown(s);auto o=s.anvil_offer();ck(o.cost==4&&o.donor_count==1&&o.result.enchant_efficiency==3&&o.result.custom_name=="New name","merge and rename");ck(take(s,i,false,t)&&i.xp_level()==16&&s.get_carried().enchant_efficiency==3&&e.slots[1].is_empty(),"merge commit");}
 for(bool quick:{false,true})for(int f=0;f<16;++f){Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={tool,1,50};e.slots[0].custom_name="A very long named pickaxe";e.slots[0].anvil_work=2;e.slots[1]={B::Iron_Ingot,4};Container_Session s;s.open(e);s.set_anvil_name("A different named tool");auto t=shown(s);auto a=e.slots[0],b=e.slots[1];auto old=i.serialize();auto expected=s.anvil_offer().result;bool ok=false,threw=false;fail_after=f;try{ok=take(s,i,quick,t);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;ck(!threw&&(ok?(e.slots[0].is_empty()&&e.slots[1].count==2&&i.xp_level()==14&&expected.anvil_work==3&&equal(quick?i.get_hotbar_slot(0):s.get_carried(),expected)):(equal(e.slots[0],a)&&equal(e.slots[1],b)&&i.serialize()==old&&s.get_carried().is_empty()&&s.anvil_name().has_value())),"allocation failure or exact commit");}
 {Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);e.slots[0]={B::Rift_Airfoil,1,300};e.slots[1]={B::Rift_Crystal,2};Container_Session s;s.open(e);auto o=s.anvil_offer();auto t=shown(s);ck(o.cost==2&&o.donor_count==2&&o.result.damage==120,"rift airfoil repair preview");ck(take(s,i,true,t)&&i.xp_level()==18&&equal(i.get_hotbar_slot(0),o.result)&&e.slots[1].is_empty(),"rift airfoil repair consumes crystals and XP");
  ck(Anvil::offer({B::Rift_Airfoil,1,300},{B::Leather,2}).result.is_empty(),"rift airfoil rejects unrelated material");}
 // The threshold is about the price, not available XP. A combined rename
 // still spends the donor; Creative may take it without consuming any XP.
 for(bool creative:{false,true})for(bool renamed:{false,true})for(bool quick:{false,true}){
  Inventory i;xp(i,100);if(creative)i.set_mode(Game_Mode::Creative);
  auto e=Block_Entity::make(Block_Entity_Type::Anvil);
  auto& left=e.slots[0];auto& right=e.slots[1];
  left={tool,1};left.anvil_work=5;
  right={B::Enchanted_Book,1};right.enchant_efficiency=1;right.anvil_work=3;
  Container_Session s;s.open(e);if(renamed)s.set_anvil_name("threshold rename");
  const auto token=shown(s);const auto before=i.serialize();const auto left_before=left,right_before=right;
  const auto o=s.anvil_offer();const int price=renamed?40:39;
  ck(o.cost==price&&o.too_expensive()==renamed&&!o.rename_only&&o.donor_count==1&&o.result.anvil_work==6&&
     o.result.enchant_efficiency==1&&o.result.custom_name==(renamed?"threshold rename":""),"exact 39/40 with buyer history, donor history, and optional rename");
  const bool ok=take(s,i,quick,token);
  if(creative||!renamed)ck(ok&&left.is_empty()&&right.is_empty()&&i.xp_level()==(creative?100:61)&&
      equal(quick?i.get_hotbar_slot(0):s.get_carried(),o.result)&&!take(s,i,quick,token),"confirm threshold offer once; Creative bypass without XP");
  else ck(!ok&&i.serialize()==before&&equal(left,left_before)&&equal(right,right_before)&&s.get_carried().is_empty(),"Survival rejects 40 even with 100 XP levels");
 }
 {Inventory i;xp(i,60);auto e=Block_Entity::make(Block_Entity_Type::Anvil);
  e.slots[0]={tool,1};e.slots[0].anvil_work=6;e.slots[0].enchant_efficiency=3;
  e.slots[1]={B::Enchanted_Book,1};e.slots[1].anvil_work=6;e.slots[1].enchant_efficiency=2;
  const auto used=e.slots[1];Container_Session s;s.open(e);
  ck(s.anvil_offer().result.is_empty(),"redundant lower rank remains a true no-op");
  s.set_anvil_name("Rename without donor");const auto token=shown(s);const auto o=s.anvil_offer();
  ck(o.cost==39&&!o.too_expensive()&&o.rename_only&&o.donor_count==0&&o.result.anvil_work==6&&
     o.result.custom_name=="Rename without donor","63 history rename capped at 39; no donor history or increment");
  ck(take(s,i,false,token)&&i.xp_level()==21&&e.slots[0].is_empty()&&equal(e.slots[1],used)&&
     equal(s.get_carried(),o.result)&&!take(s,i,false,token),"rename-only preserves unused donor and applies once");
  ck(s.close(i)&&equal(e.slots[1],used)&&s.get_carried().is_empty(),"close returns the cursor output without altering the station-owned donor");
  s.open(e);s.click_slot(1,i);
  ck(equal(s.get_carried(),used)&&s.close(i),"ordinary withdrawal returns the untouched anvil-owned donor");
  bool seen_result=false,seen_unused=false;
  for(size_t slot=0;slot<36;++slot){const auto& item=i.get_panel_slot(slot);seen_result|=equal(item,o.result);seen_unused|=equal(item,used);}
  ck(seen_result&&seen_unused&&e.slots[0].is_empty()&&e.slots[1].is_empty()&&s.get_carried().is_empty(),
     "output and returned donor both preserve their original histories");
 
 }
 {Item_Stack left{tool,1,80},right{tool,1,60};left.anvil_work=2;right.anvil_work=1;
  const auto o=Anvil::offer(left,right);
  ck(o.result.damage==28&&o.cost==6&&o.donor_count==1&&o.result.anvil_work==3,"same tool preserves both remaining durabilities and adds 12 percent raw base");
  left.damage=0;right.damage=100;
  ck(Anvil::offer(left,right).result.is_empty(),"full repair target and no change remains no-op");
 }
 {Item_Stack left{tool,1,50};Item_Stack input{B::Iron_Ingot,1};
  constexpr int price[]{1,2,4,8,16,32,64};
  for(int g=0;g<=6;++g){
   const auto o=Anvil::offer(left,input);
   ck(o.cost==price[g]&&o.too_expensive()==(g==6)&&o.result.damage==25&&o.donor_count==1&&
      o.result.anvil_work==std::min(6,g+1),"repeated repair progression/cost/cap");
   left=o.result;left.damage=50; // Use the repaired item again, then simulate ordinary wear.
  }
 }
 {Item_Stack left{tool,1};left.enchant_silk_touch=1;left.anvil_work=2;
  Item_Stack right{B::Enchanted_Book,1};right.enchant_fortune=1;right.anvil_work=1;
  const auto failed=Anvil::offer(left,right);
  ck(failed.result.is_empty()&&failed.donor_count==0&&failed.cost==0,"all-conflicting book is rejected entirely");
  right.enchant_efficiency=2;
  const auto mixed=Anvil::offer(left,right);
  ck(mixed.result.enchant_silk_touch==1&&mixed.result.enchant_fortune==0&&mixed.result.enchant_efficiency==2&&
     mixed.cost==7&&mixed.donor_count==1&&mixed.result.anvil_work==3,"compatible change applies; conflict only adds one level");
  right.enchant_efficiency=0;right.enchant_fortune=0;right.enchant_depth_grip=1;
  ck(Anvil::offer(left,right).result.is_empty(),"book with only inapplicable rank rejected");
  right.enchant_efficiency=2;
  const auto unsupported=Anvil::offer(left,right);
  ck(unsupported.cost==6&&unsupported.donor_count==1&&unsupported.result.enchant_efficiency==2&&
     unsupported.result.enchant_depth_grip==0,"nonmatching family adds no conflict penalty");
 
 }

 // Ordinary stack label path (Java actual item counts 1, 4 and 64;
 // rename/remove label cost one level, no prior work generated).
 constexpr const char* filter_name="Filter - do not sort";
 for(int count:{1,4,64})for(bool quick:{false,true})for(bool creative:{false,true})
 for(bool removing:{false,true}){
  Inventory i;xp(i,20);if(creative)i.set_mode(Game_Mode::Creative);
  auto e=Block_Entity::make(Block_Entity_Type::Anvil);Container_Session s;s.open(e);
  Item_Stack input{B::Stone,count};if(removing)input.custom_name=filter_name;
  *i.get_panel_slot_mutable(0)=input;
  if(quick)s.quick_move(2,i);else{s.click_slot(2,i);s.click_slot(0,i);}
  bool ok=equal(e.slots[0],input)&&i.get_panel_slot(0).is_empty()&&!s.has_carried();
  ok&=s.anvil_offer().result.is_empty(); // no implicit rename
  s.set_anvil_name(removing?"":filter_name);
  const auto offer=s.anvil_offer();const auto token=shown(s);
  Item_Stack result=input;result.custom_name=removing?"":filter_name;
  ok&=offer.rename_only&&offer.cost==1&&offer.donor_count==0&&equal(offer.result,result)&&
       take(s,i,quick,token)&&e.slots[0].is_empty()&&e.slots[1].is_empty()&&
       i.xp_level()==(creative?20:19)&&!take(s,i,quick,token)&&
       equal(quick?i.get_hotbar_slot(0):s.get_carried(),result);
  ck(ok,"real anvil click/shift placement and exact whole-stack rename/removal in Survival/Creative");
 }
 {
  Item_Stack input{B::Stone,4};
  ck(Anvil::target(input)&&!Anvil::equipment_target(input)&&!Anvil::donor(input)&&
     Anvil::donor({B::Cobblestone,4})&&Anvil::offer(input,{},std::string("")).result.is_empty(),
     "ordinary label input is not a new repair donor, old material donor unchanged");
  input.custom_name=filter_name;
  ck(Anvil::offer(input,{},std::string(filter_name)).result.is_empty()&&
     Anvil::offer(input,{B::Iron_Ingot,1},std::string("new")).result.is_empty()&&
     Anvil::offer(input,{B::Enchanted_Book,1},std::string("new")).result.is_empty()&&
     Anvil::repair_offer(input,input).result.is_empty(),"same-label and nonempty donor rejected, no ordinary-stack repair");
  for(int mode=0;mode<7;++mode){
   Item_Stack bad{B::Stone,4};
   if(mode==0)bad.count=65;
   if(mode==1)bad.damage=1;
   if(mode==2)bad.anvil_work=1;
   if(mode==3)bad.enchant_efficiency=1;
   if(mode==4)bad.survey_id=1;
   if(mode==5)bad.type=B::Experience_Orb;
   if(mode==6){bad.type=tool;bad.count=2;}
   ck(!Anvil::target(bad)&&Anvil::offer(bad,{},std::string(filter_name)).result.is_empty(),
      "malformed or nonordinary stack cannot acquire rename-only result");
  }
 }
 for(int mode=0;mode<4;++mode){
  Inventory i;xp(i,mode==0?0:20);auto e=Block_Entity::make(Block_Entity_Type::Anvil);
  e.slots[0]={B::Stone,64};Container_Session s;s.open(e);s.set_anvil_name(filter_name);
  const auto token=shown(s);
  if(mode==1)for(size_t k=0;k<Inventory::k_panel_slot_count;++k)*i.get_panel_slot_mutable(k)={B::Dirt,64};
  if(mode==2)e.slots[0].count=63; // stale full-stack preview cannot consume a new count.
  if(mode==3)e.slots[1]={B::Iron_Ingot,1}; // donor added after the display.
  const auto a=e.slots[0],b=e.slots[1];const auto old=i.serialize();
  ck(!take(s,i,mode==1,token)&&equal(e.slots[0],a)&&equal(e.slots[1],b)&&
     i.serialize()==old&&s.get_carried().is_empty(),"whole stack no XP/full inventory/stale count/stale donor rejects atomically");
 }
 for(bool quick:{false,true})for(int f=0;f<16;++f){
  Inventory i;xp(i);auto e=Block_Entity::make(Block_Entity_Type::Anvil);
  e.slots[0]={B::Stone,64};e.slots[0].custom_name="A long previously named filter stack";
  Container_Session s;s.open(e);s.set_anvil_name("A new rather long filter stack name");const auto token=shown(s);
  const auto a=e.slots[0],expected=s.anvil_offer().result;const auto old=i.serialize();
  bool ok=false,threw=false;fail_after=f;try{ok=take(s,i,quick,token);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
  ck(!threw&&(ok?(e.slots[0].is_empty()&&i.xp_level()==19&&
       equal(quick?i.get_hotbar_slot(0):s.get_carried(),expected)):
       (equal(e.slots[0],a)&&i.serialize()==old&&s.get_carried().is_empty()&&s.anvil_name().has_value())),
     "named stack allocation failure or exactly one paid complete commit");
 }
 {
  Item_Stack named{B::Stone,4};named.custom_name=filter_name;Item_Stack cursor;
  Inventory::click_stacks(named,cursor,true);
  bool ok=named.count==2&&cursor.count==2&&Item_Stack_Transfer::same(named,cursor);
  Inventory::click_stacks(named,cursor,false);
  ok&=named.count==4&&cursor.is_empty()&&named.custom_name==filter_name;
  auto hopper=Block_Entity::make(Block_Entity_Type::Hopper);
  hopper.slots[0]={B::Stone,41};
  for(size_t n=1;n<5;++n){hopper.slots[n]={B::Dirt,1};hopper.slots[n].custom_name=filter_name;}
  Item_Stack plain{B::Dirt,1};Item_Stack label=hopper.slots[1];
  ok&=!Hopper::insert_one(plain,hopper,0,5)&&plain.count==1&&
     Hopper::insert_one(label,hopper,0,5)&&label.is_empty()&&hopper.slots[1].count==2&&
     hopper.slots[1].custom_name==filter_name;
  ck(ok,"ordinary named stack split/merge and exact same-ID hopper label filtering");
 }
 // Independent material/identical-item formulas on a seeded corpus (no books,
 // no production code for expected prices; damage/donor/quantity/history/threshold
 // checked on realistic varied boundaries, including a completely unspent donor).
 std::mt19937 rng(20261210);
 const auto prior=[](int g){return (1<<g)-1;};
 for(int n=0;n<2000;++n){
  Item_Stack a{tool,1,int(rng()%101)},b{};
  a.anvil_work=rng()%7;
  const bool material=(rng()%2)!=0;
  if(material)b={B::Iron_Ingot,int(1+rng()%4)};
  else{b={tool,1,int(rng()%101)};b.anvil_work=rng()%7;}
  const bool rename=(rng()%2)!=0;
  const std::optional<std::string> name=rename?std::optional<std::string>{"New label"}:std::nullopt;
  const int need=(a.damage+24)/25;
  const int units=material?std::min(b.count,need):0;
  const int repaired=material?std::max(0,a.damage-25*units):std::max(0,a.damage+b.damage-112);
  const int used=repaired<a.damage?(material?units:1):0;
  const int price=used?(material?units:2)+prior(a.anvil_work)+prior(b.anvil_work)+(rename?1:0):
                      rename?std::min(39,1+prior(a.anvil_work)):0;
  const int history=used?std::min(6,1+std::max<int>(a.anvil_work,b.anvil_work)):a.anvil_work;
  const auto actual=Anvil::offer(a,b,name);
  ck(actual.cost==price&&actual.donor_count==used&&actual.too_expensive()==(price>=40)&&
     (used||rename?actual.result.type==tool&&actual.result.count==1&&actual.result.anvil_work==history&&
                     actual.result.damage==repaired&&actual.result.custom_name==(rename?"New label":""):
                   actual.result.is_empty()),"independent action/repair formula corpus");
 }
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
