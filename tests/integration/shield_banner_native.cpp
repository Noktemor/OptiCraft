#include "world/crafting/Item_Decoration.h"
#include "world/enchanting/Anvil.h"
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
    size_t hand=0,bench=0,machine=0;
    for(unsigned n=0;n<Shield_Banner::count;++n){
        const auto banner=B(Banner_Rules::first+n),variant=Shield_Banner::from_banner(banner);
        ck(Shield_Banner::decorated(variant)&&get_block_props(variant).max_durability==336&&max_stack_for(variant)==1&&!get_block_props(variant).show_in_creative,"real unique registered variant");
        const auto atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
        ck(atlas->has_sprite("oc_patterned_shield_"+std::to_string(n)),"actual shield sprite");
        Item_Stack shield{B::Banded_Shield,1,47};shield.custom_name="Trail guard";shield.enchant_durability=1;shield.anvil_work=2;
        auto expected=shield;expected.type=variant;
        for(int x=0;x<4;++x)for(int y=0;y<4;++y)if(x!=y){
            Inventory inv;inv.set_mode(Game_Mode::Survival);place(inv,0,x,shield);place(inv,1,y,{banner,2});
            ck(eq(inv.peek_craft_output(),expected),"personal preview preserves attributes");inv.click_craft_output();
            ck(eq(inv.get_carried_stack(),expected)&&inv.get_craft_slot(x).is_empty()&&inv.get_craft_slot(y).count==1,"personal exact craft");++hand;
        }
        for(int x=0;x<9;++x)for(int y=0;y<9;++y)if(x!=y){
            auto e=Block_Entity::make(E::Crafting_Table);e.slots[x]=shield;e.slots[y]={banner,2};
            Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session session;session.open(e);
            ck(eq(session.peek_crafting_output(),expected),"bench preview");session.click_slot(session.get_output_slot_index(),inv);
            ck(eq(session.get_carried(),expected)&&e.slots[x].is_empty()&&e.slots[y].count==1,"bench exact craft");++bench;
        }
        auto e=Block_Entity::make(E::Copper_Assembler);e.slots[0]=shield;e.slots[8]={banner,2};
        auto match=[](auto const&){return static_cast<const Recipe*>(nullptr);};
        ck(!Copper_Assembler::fire(e,match,[&](std::span<const Item_Stack> out){ck(out.size()==1&&eq(out[0],expected),"machine offer");return false;})&&eq(e.slots[0],shield)&&e.slots[8].count==2,"no debit on failure");
        ck(Copper_Assembler::fire(e,match,[&](std::span<const Item_Stack> out){ck(out.size()==1&&eq(out[0],expected),"machine actual output");return true;})&&e.slots[0].is_empty()&&e.slots[8].count==1,"machine exact debit");++machine;
        std::array<Item_Stack,4> already{expected,Item_Stack{banner,1},{},{}};
        ck(!Item_Decoration::shield_plan(already),"existing motif cannot be replaced");
        auto repair=Anvil::offer(expected,{B::Spruce_Planks,1});ck(!repair.result.is_empty()&&repair.result.type==variant&&repair.result.damage<expected.damage&&repair.result.custom_name==expected.custom_name,"repair keeps variant");
    }
    std::cout<<"PASS all 80 original shield patterns, "<<hand<<" personal and "<<bench<<" bench layouts, "<<machine<<" copper assemblies, repair and metadata\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
