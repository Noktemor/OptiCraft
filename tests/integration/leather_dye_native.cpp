#include "world/crafting/Leather_Dye.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Copper_Assembler.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static bool eq(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static B pigment(unsigned i){return static_cast<B>(447+i);}
static void place(Inventory& inv,size_t panel,size_t grid,Item_Stack s){
    *inv.get_panel_slot_mutable(panel)=std::move(s);inv.click_panel_slot(panel);
    inv.click_craft_slot(grid,false);ck(inv.get_carried_stack().is_empty(),"actual cursor transfer");
}
static bool in_bag(Inventory& inv,const Item_Stack& target){
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)if(eq(*inv.get_panel_slot_mutable(i),target))return true;
    return false;
}
static void fill(Inventory& inv){for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*inv.get_panel_slot_mutable(i)={B::Stone,64};}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    size_t combinations=0,hand=0,bench=0,permutations=0;
    for(auto t:{B::Leather_Helmet,B::Leather_Chestplate,B::Leather_Leggings,B::Leather_Boots})for(unsigned d=0;d<16;++d){
        Item_Stack a{t,1,3};a.custom_name="Dyed gear";a.enchant_protection=1;a.anvil_work=2;
        auto expect=a;expect.leather_color=Leather_Dye::pack(Leather_Dye::palette[d]);
        for(int x=0;x<4;++x)for(int y=0;y<4;++y)if(x!=y){
            Inventory inv;inv.set_mode(Game_Mode::Survival);
            place(inv,0,x,a);place(inv,1,y,{pigment(d),2});
            ck(eq(inv.peek_craft_output(),expect),"2x2 preview all metadata");
            inv.click_craft_output();ck(eq(inv.get_carried_stack(),expect),"2x2 cursor output");
            ck(inv.get_craft_slot(x).is_empty()&&inv.get_craft_slot(y).count==1,"exact personal debit");
            ++hand;
        }
        for(int x=0;x<9;++x)for(int y=0;y<9;++y)if(x!=y){
            auto e=Block_Entity::make(E::Crafting_Table);e.slots[x]=a;e.slots[y]={pigment(d),2};
            Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session s;s.open(e);
            ck(eq(s.peek_crafting_output(),expect),"3x3 preview");
            s.click_slot(s.get_output_slot_index(),inv);
            ck(eq(s.get_carried(),expect)&&e.slots[x].is_empty()&&e.slots[y].count==1,"3x3 pay+take");
            ++bench;
        }
        ++combinations;
    }
    Item_Stack a{B::Leather_Helmet,1,4};a.custom_name="Old color";a.leather_color=0x01a94287u;a.enchant_protection=2;a.anvil_work=1;
    std::array<Item_Stack,4> m{a,Item_Stack{pigment(14),3},Item_Stack{pigment(11),2},Item_Stack{}};
    const auto plan=Leather_Dye::plan(m);ck(plan&&plan->leather_color!=a.leather_color,"mix old pigment");
    auto pure=a;pure.leather_color=0; m[0]=pure;auto noold=Leather_Dye::plan(m);ck(noold&&noold->leather_color!=plan->leather_color,"old color participates");
    m[0]=a;std::array<int,4> order{0,1,2,3};
    do{std::array<Item_Stack,4> n;for(int i=0;i<4;++i)n[i]=m[order[i]];auto r=Leather_Dye::plan(n);ck(r&&eq(*r,*plan),"permutation");++permutations;}while(std::next_permutation(order.begin(),order.end()));
    auto malformed=m;malformed[3]=a;ck(!Leather_Dye::plan(malformed),"two gear reject");malformed=m;malformed[3]={B::Stone,1};ck(!Leather_Dye::plan(malformed),"foreign item reject");malformed=m;malformed[0]={B::Iron_Helmet,1};ck(!Leather_Dye::plan(malformed),"non-leather reject");malformed=m;malformed[0]={};ck(!Leather_Dye::plan(malformed),"no gear reject");malformed=m;malformed[2]={};malformed[1]={};ck(!Leather_Dye::plan(malformed),"no pigment reject");
    // Full player bag + occupied cursor never debits any slots.
    Inventory handfail;handfail.set_mode(Game_Mode::Survival);place(handfail,0,0,a);place(handfail,1,1,{pigment(15),3});auto expected=handfail.peek_craft_output();
    handfail.set_carried_stack({B::Stone,1});handfail.click_craft_output();
    ck(eq(handfail.get_craft_slot(0),a)&&handfail.get_craft_slot(1).count==3,"blocked cursor");
    handfail.set_carried_stack({});fill(handfail);handfail.quick_craft_output();
    ck(eq(handfail.get_craft_slot(0),a)&&handfail.get_craft_slot(1).count==3,"blocked shift");
    *handfail.get_panel_slot_mutable(0)={};handfail.quick_craft_output();
    ck(in_bag(handfail,expected)&&handfail.get_craft_slot(0).is_empty()&&handfail.get_craft_slot(1).count==2,"personal shift stops after gear not ink");
    auto benchfail=Block_Entity::make(E::Crafting_Table);benchfail.slots[0]=a;benchfail.slots[8]={pigment(15),3};Inventory bag;bag.set_mode(Game_Mode::Survival);fill(bag);Container_Session session;session.open(benchfail);
    session.click_slot(9,bag);session.click_slot(session.get_output_slot_index(),bag);
    ck(eq(benchfail.slots[0],a)&&benchfail.slots[8].count==3,"bench blocked cursor");
    session.click_slot(9,bag);session.quick_move(session.get_output_slot_index(),bag);
    ck(eq(benchfail.slots[0],a)&&benchfail.slots[8].count==3,"bench full");
    *bag.get_panel_slot_mutable(0)={};session.quick_move(session.get_output_slot_index(),bag);
    ck(in_bag(bag,expected)&&benchfail.slots[0].is_empty()&&benchfail.slots[8].count==2,"bench shift stops after gear");
    auto machine=Block_Entity::make(E::Copper_Assembler);machine.slots[0]=a;machine.slots[7]={pigment(11),2};machine.slots[8]={pigment(14),3};
    auto match=[](auto const&){return static_cast<const Recipe*>(nullptr);};
    int offers=0;ck(!Copper_Assembler::fire(machine,match,[&](std::span<const Item_Stack> out){++offers;ck(out.size()==1&&eq(out[0],*plan),"exact offer");return false;}),"machine failure");
    ck(eq(machine.slots[0],a)&&machine.slots[7].count==2&&machine.slots[8].count==3,"machine no debit on failure");
    ck(Copper_Assembler::fire(machine,match,[&](std::span<const Item_Stack> out){++offers;ck(out.size()==1&&eq(out[0],*plan),"exact commit");return true;}),"machine success");
    ck(machine.slots[0].is_empty()&&machine.slots[7].count==1&&machine.slots[8].count==2&&offers==2,"machine exact pay");
    std::cout<<"PASS "<<combinations<<" armor/pigment pairs, "<<hand<<" hand placements, "<<bench<<" bench placements, "<<permutations<<" mixed permutations; prior color, all fields, cursor/full shift and assembler admission verified.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
