#include "world/crafting/Banner_Copy.h"
#include "world/crafting/Document_Copy.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Copper_Assembler.h"
#include "world/storage/Inventory_Codec.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static bool eq(const Item_Stack&a,const Item_Stack&b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static void place(Inventory& i,size_t grid,const Item_Stack& item){
    *i.get_panel_slot_mutable(0)=item;i.click_panel_slot(0);i.click_craft_slot(grid,false);
    ck(i.get_carried_stack().is_empty(),"normal clicked ingredient");
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    unsigned personal=0,bench=0,machines=0;
    auto match=[](const auto& grid){return Recipe_Registry::get_instance().match(grid);};
    for(unsigned pattern=1;pattern<Banner_Rules::designs;++pattern)for(unsigned c=0;c<Banner_Rules::colors;++c){
        Item_Stack orig{B(Banner_Rules::first+pattern*Banner_Rules::colors+c),2};orig.custom_name="Guild standard";
        const Item_Stack blank{B(Banner_Rules::first+c),3};auto expected=orig;expected.count=1;
        ck(get_block_props(orig.type).shape==Block_Shape::Banner&&get_block_props(blank.type).shape==Block_Shape::Banner,"registered banner assets");
        for(unsigned x=0;x<4;++x)for(unsigned y=0;y<4;++y)if(x!=y){
            Inventory inv;inv.set_mode(Game_Mode::Survival);place(inv,x,orig);place(inv,y,blank);
            ck(eq(inv.peek_craft_output(),expected),"personal preview exact pattern");
            inv.click_craft_output();ck(eq(inv.get_carried_stack(),expected)&&eq(inv.get_craft_slot(x),orig)&&inv.get_craft_slot(y).count==2,"one blank only; source stack retained");++personal;
        }
        for(unsigned x=0;x<9;++x)for(unsigned y=0;y<9;++y)if(x!=y){
            auto t=Block_Entity::make(E::Crafting_Table);t.slots[x]=orig;t.slots[y]=blank;
            Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session ui;ui.open(t);
            ck(eq(ui.peek_crafting_output(),expected),"table preview");
            ui.click_slot(ui.get_output_slot_index(),inv);ck(eq(ui.get_carried(),expected)&&eq(t.slots[x],orig)&&t.slots[y].count==2,"precise table debit");++bench;
        }
        auto e=Block_Entity::make(E::Copper_Assembler);e.slots[0]=orig;e.slots[8]=blank;
        ck(!Copper_Assembler::fire(e,match,[&](auto result){ck(result.size()==1&&eq(result[0],expected),"reject offered pattern");return false;}),"failed publication");
        ck(eq(e.slots[0],orig)&&eq(e.slots[8],blank),"failed batch does not mutate source or blank");
        ck(Copper_Assembler::fire(e,match,[&](auto result){ck(result.size()==1&&eq(result[0],expected),"successful batch exact");return true;}),"pulse");
        ck(eq(e.slots[0],orig)&&e.slots[8].count==2,"one blank per pulse");++machines;
    }
    Item_Stack source{B(860),1};source.custom_name="Copy original";
    Item_Stack plain{B(844),3},wrong{B(845),1},named=plain;named.custom_name="Keep this blank";
    std::array<Item_Stack,4> a={source,wrong,{},{}};
    ck(!Banner_Copy::plan(a),"wrong base");
    a[1]=named;ck(!Banner_Copy::plan(a),"named blank protected");
    a[1]=plain;a[2]=source;ck(!Banner_Copy::plan(a),"two originals refused");
    a[2]={B::Stone,1};ck(!Banner_Copy::plan(a),"extra ingredient refused");
    a[2]={};ck(bool(Banner_Copy::plan(a)),"valid copy");
    Inventory full;full.set_mode(Game_Mode::Survival);auto t=Block_Entity::make(E::Crafting_Table);t.slots[0]=source;t.slots[4]=plain;
    Container_Session ui;ui.open(t);
    for(unsigned i=0;i<full.get_panel_slot_count();++i)*full.get_panel_slot_mutable(i)={B::Stone,64};
    ui.quick_move(ui.get_output_slot_index(),full);ck(eq(t.slots[4],plain)&&eq(t.slots[0],source),"full destination no destruction");
    *full.get_panel_slot_mutable(0)={};
    ui.quick_move(ui.get_output_slot_index(),full);
    ck(t.slots[4].is_empty()&&eq(t.slots[0],source)&&full.get_panel_slot(0).count==3&&Item_Stack_Transfer::same(full.get_panel_slot(0),source),"shift consumes three blanks only");
    Inventory reopened;reopened.deserialize(full.serialize());ck(eq(reopened.get_panel_slot(0),full.get_panel_slot(0)),"named pattern save");
    std::cout<<"PASS "<<personal<<" personal "<<bench<<" table "<<machines<<" assembler cases; full destination, mismatches, exact name and stacked blanks.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
