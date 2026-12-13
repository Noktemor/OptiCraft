// Реальные Inventory, Container_Session и Hopper; только реестр и рецепт — тестовые.
#include "entities/player/Inventory.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Hopper.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>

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

Block_Registry::Block_Registry(){m_properties.resize(1100);}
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
static Item_Stack named(int count){Item_Stack s{B::Stone,count};s.custom_name="long named item 012345678901234567890123456789";s.enchant_fortune=2;return s;}
static bool equal(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Hopper::same(a,b);}
static int count(const Inventory& inv,B type){int n=0;for(size_t i=0;i<36;++i){auto s=inv.get_panel_slot(i);if(s.type==type)n+=s.count;}return n;}
static int count(const Block_Entity& e,B type){int n=0;for(auto& s:e.slots)if(s.type==type)n+=s.count;return n;}
static void full_except_one(Inventory& inv){for(size_t i=0;i<36;++i)*inv.get_panel_slot_mutable(i)={B::Dirt,64};*inv.get_panel_slot_mutable(27)={B::Stone,64};*inv.get_panel_slot_mutable(0)={B::Stone,63};}
int main(){
    (void)Block_Registry::get_instance();(void)Recipe_Registry::get_instance();
    int passed=0,total=0;
    const auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    {
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        const auto special=B(Arrow_Ammo::first+2);
        *inv.get_panel_slot_mutable(27)={B::Bow,1};
        *inv.get_panel_slot_mutable(28)={B::Arrow,2};
        *inv.get_panel_slot_mutable(29)={special,1};
        inv.select_index(2);inv.swap_offhand();inv.select_index(0);
        check(!inv.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,
            [](const Item_Stack&){return false;})&&inv.offhand().count==1,"failed arrow publication preserves offhand");
        B shot=B::Air;
        auto publish=[&](const Item_Stack& ammo){shot=ammo.type;return ammo.count==1;};
        check(inv.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,publish)&&
            shot==special&&inv.offhand().is_empty()&&inv.get_hotbar_slot(1).count==2,"bow takes offhand before plain arrows");
        check(inv.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,publish)&&
            shot==B::Arrow&&inv.get_hotbar_slot(1).count==1,"plain arrow fallback once tipped slot is empty");
    }
    // Именованные данные в несколько слотов: отказ на любой точке подготовки.
    for(int f=0;f<10;++f){
        Inventory inv;const auto source=named(132);*inv.get_panel_slot_mutable(27)=named(63);
        const auto before=inv.serialize();int result=-1;bool threw=false;
        fail_after=f;try{result=inv.try_add_stack(source);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
        check(threw?inv.serialize()==before:(result==132&&count(inv,B::Stone)==195),"insert fault atomicity");
    }
    {
        Inventory inv;*inv.get_panel_slot_mutable(27)=named(10);auto plain=Item_Stack{B::Stone,4};
        inv.try_add_stack(plain);check(equal(inv.get_hotbar_slot(0),named(10))&&equal(inv.get_hotbar_slot(1),plain),"plain and named stacks separated");
        auto other=named(3);other.enchant_fortune=1;inv.try_add_stack(other);
        check(equal(inv.get_hotbar_slot(0),named(10))&&equal(inv.get_hotbar_slot(2),other),"enchantments separated");
    }
    {
        Inventory inv;full_except_one(inv);inv.set_carried_stack({B::Dirt,1});inv.click_craft_slot(0);const auto before=inv.serialize();
        inv.quick_craft_output();check(inv.serialize()==before&&inv.get_craft_slot(0).count==1,"2x2 insufficient room leaves original slots intact");
        *inv.get_panel_slot_mutable(1)={};inv.quick_craft_output();check(inv.get_craft_slot(0).is_empty()&&count(inv,B::Stone)==131,"2x2 exact craft success");
    }
    {
        Inventory inv;full_except_one(inv);auto chest=Block_Entity::make(Block_Entity_Type::Crafting_Table);chest.slots[0]={B::Dirt,1};Container_Session s;s.open(chest);const auto before=inv.serialize();
        s.quick_move(Container_Session::k_output_slot,inv);check(inv.serialize()==before&&chest.slots[0].count==1,"3x3 insufficient room leaves original slots intact");
        *inv.get_panel_slot_mutable(1)={};s.quick_move(Container_Session::k_output_slot,inv);check(chest.slots[0].is_empty()&&count(inv,B::Stone)==131,"3x3 exact craft success");
    }
    for(int f=0;f<6;++f){
        Inventory inv;auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=named(1);Container_Session s;s.open(chest);s.click_slot(0,inv);
        const auto original=named(1);fail_after=f;try{s.click_slot(chest.slots.size(),inv);}catch(const std::bad_alloc&){}fail_after=-1;
        check(count(inv,B::Stone)+s.get_carried().count+inv.get_carried_stack().count==1&&
            (equal(inv.get_panel_slot(0),original)||equal(s.get_carried(),original)),"container cursor single ownership");
    }
    for(int f=0;f<14;++f){
        Inventory inv;auto chest=Block_Entity::make(Block_Entity_Type::Chest);Container_Session s;s.open(chest);s.click_slot(0,inv);
        *inv.get_panel_slot_mutable(0)=named(130);chest.slots[0]=named(63);auto old=chest.slots;auto before=inv.serialize();bool threw=false;
        fail_after=f;try{s.quick_move(chest.slots.size(),inv);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
        bool unchanged=inv.serialize()==before;for(size_t i=0;i<old.size();++i)unchanged &= equal(old[i],chest.slots[i]);
        check(threw?unchanged:count(chest,B::Stone)+count(inv,B::Stone)==193,"shift to container fault atomicity");
    }
    for(int f=0;f<6;++f){
        auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=named(63);auto source=named(130);auto old=chest.slots;bool threw=false;
        fail_after=f;try{Hopper::insert_stack(source,chest);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
        bool unchanged=equal(source,named(130));for(size_t i=0;i<old.size();++i)unchanged &= equal(old[i],chest.slots[i]);
        check(threw?unchanged:source.count+count(chest,B::Stone)==193,"hopper pickup fault atomicity");
    }
    {
        Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)={B::Stone,5};
        check(!inv.consume_selected(-2)&&inv.get_hotbar_slot(0).count==5,"negative consumption rejected");
        bool ok=true;fail_after=0;try{ok=inv.try_add(B::Dirt,130)==130;}catch(...){ok=false;}fail_after=-1;
        check(ok&&count(inv,B::Dirt)==130,"unnamed insertion without allocations");
    }
    for(int f=0;f<5;++f){
        Inventory inv;*inv.get_panel_slot_mutable(0)=named(5);auto before=inv.get_panel_slot(0);bool threw=false;
        fail_after=f;try{inv.right_click_panel_slot(0);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
        check(threw?(equal(inv.get_panel_slot(0),before)&&inv.get_carried_stack().is_empty()):
            (equal(inv.get_panel_slot(0),named(2))&&equal(inv.get_carried_stack(),named(3))),"right click split fault atomicity");
    }
    {
        Inventory inv;inv.set_carried_stack(named(2));auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]={B::Dirt,5};Container_Session s;s.open(chest);s.click_slot(0,inv);s.click_slot(chest.slots.size(),inv);
        check(equal(inv.get_carried_stack(),named(2))&&inv.get_panel_slot(0).count==5&&s.get_carried().is_empty(),"separate player and container cursors");
    }
    for(int f=0;f<15;++f){
        Inventory inv;auto a=Block_Entity::make(Block_Entity_Type::Chest);auto b=Block_Entity::make(Block_Entity_Type::Chest);for(auto& slot:a.slots)slot={B::Dirt,64};a.slots.back()=named(63);*inv.get_panel_slot_mutable(0)=named(130);Container_Session s;s.open(a);
        const auto before=inv.serialize();auto olda=a.slots,oldb=b.slots;bool threw=false;
        fail_after=f;try{s.quick_move(a.slots.size()+b.slots.size(),inv,&b);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;
        bool unchanged=inv.serialize()==before;for(size_t i=0;i<olda.size();++i)unchanged &= equal(olda[i],a.slots[i])&&equal(oldb[i],b.slots[i]);
        check(threw?unchanged:count(a,B::Stone)+count(b,B::Stone)+count(inv,B::Stone)==193,"double chest shift fault atomicity");
    }
    std::cout<<"RESULT_INVENTORY_TRANSFER "<<passed<<"/"<<total<<'\n';return passed==total?0:1;
}
