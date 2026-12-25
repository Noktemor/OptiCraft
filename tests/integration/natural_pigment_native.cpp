#include "world/crafting/Leather_Dye.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Copper_Assembler.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
using E=Block_Entity_Type;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static bool eq(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static void place(Inventory& inv,size_t panel,size_t grid,Item_Stack s){
    *inv.get_panel_slot_mutable(panel)=std::move(s);
    inv.click_panel_slot(panel);inv.click_craft_slot(grid,false);ck(inv.get_carried_stack().is_empty(),"placement");
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::array<std::pair<B,unsigned>,4> sources={{{B::Bone_Meal,0},{B::Lapis_Lazuli,11},{B::Cocoa_Beans,12},{B::Soot_Ink,15}}};
    unsigned hand=0,bench=0,assembler=0,conversions=0;
    for(auto [source,color]:sources){
        ck(Sheep_Fleece::dye_color(source)==int(color),"shared fleece source");
        const auto dye=B(447+color);
        for(auto armor:{B::Leather_Helmet,B::Leather_Chestplate,B::Leather_Leggings,B::Leather_Boots}){
            Item_Stack original{armor,1,3};original.custom_name="Natural pigment";original.enchant_protection=2;original.anvil_work=1;
            Item_Stack expect=original;expect.leather_color=Leather_Dye::pack(Leather_Dye::palette[color]);
            for(int x=0;x<4;++x)for(int y=0;y<4;++y)if(x!=y){
                Inventory inv;inv.set_mode(Game_Mode::Survival);place(inv,0,x,original);place(inv,1,y,{source,2});
                ck(eq(inv.peek_craft_output(),expect),"natural pigment personal preview");
                inv.click_craft_output();ck(eq(inv.get_carried_stack(),expect)&&inv.get_craft_slot(x).is_empty()&&inv.get_craft_slot(y).count==1,"precise personal debit");
                ++hand;
            }
            for(int x=0;x<9;++x)for(int y=0;y<9;++y)if(x!=y){
                auto e=Block_Entity::make(E::Crafting_Table);e.slots[x]=original;e.slots[y]={source,2};
                Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session s;s.open(e);
                ck(eq(s.peek_crafting_output(),expect),"bench preview");
                s.click_slot(s.get_output_slot_index(),inv);
                ck(eq(s.get_carried(),expect)&&e.slots[x].is_empty()&&e.slots[y].count==1,"precise bench debit");++bench;
            }
            auto e=Block_Entity::make(E::Copper_Assembler);e.slots[0]=original;e.slots[8]={source,2};
            auto match=[](auto const& grid){return Recipe_Registry::get_instance().match(grid);};
            ck(!Copper_Assembler::fire(e,match,[&](auto out){ck(out.size()==1&&eq(out[0],expect),"reject offer");return false;}),"reject");
            ck(eq(e.slots[0],original)&&e.slots[8].count==2,"atomic rejection");
            ck(Copper_Assembler::fire(e,match,[&](auto out){ck(out.size()==1&&eq(out[0],expect),"publish offer");return true;}),"success");
            ck(e.slots[0].is_empty()&&e.slots[8].count==1,"one debit");++assembler;
            std::array<Item_Stack,4> direct={original,Item_Stack{source,1},Item_Stack{B(461),1},{}},converted=direct;converted[1].type=dye;
            auto a=Leather_Dye::plan(direct),b=Leather_Dye::plan(converted);ck(a&&b&&eq(*a,*b),"mixed source identical color");
        }
        // Explicit dye alternatives make existing block recipes reachable.
        if(source==B::Bone_Meal||source==B::Lapis_Lazuli||source==B::Cocoa_Beans){
            for(int x=0;x<4;++x){
                Inventory i;i.set_mode(Game_Mode::Survival);place(i,0,x,{source,2});
                ck(eq(i.peek_craft_output(),{dye,1}),"convert to ordinary dye");i.click_craft_output();
                ck(eq(i.get_carried_stack(),{dye,1})&&i.get_craft_slot(x).count==1,"conversion debit");++conversions;
            }
        }
    }
    ck(Sheep_Fleece::dye_color(B::Bone)==-1&&Sheep_Fleece::dye_color(B::Lapis_Ore)==-1&&Sheep_Fleece::dye_color(B::Stone)==-1,"reject raw wrong materials");
    std::cout<<"PASS "<<hand<<" personal, "<<bench<<" workbench, "<<assembler<<" assembler direct natural pigment cases, "<<conversions<<" dye conversions.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
