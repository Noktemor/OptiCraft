// Exact Stage135: link this with tools/link_mesh_fixture.py and run from BUILD.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/crafting/Workbench_Arrangement.h"
#include "world/blocks/Bookshelf.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include <cassert>
#include <cstdlib>
#include <iostream>

using B=Block_Types;
struct Seen {
    enum Dest { TableCursor, PersonalCursor, InventorySlots };
    const Recipe* wanted=nullptr;
    Container_Session* session=nullptr;
    Inventory* inventory=nullptr;
    Block_Entity* table=nullptr;
    Dest dest=TableCursor;
    int grain_before=0;
    int calls=0;
    Recipe_Craft_Notice monitor() noexcept {
        return {this,[](void* opaque,const Recipe* r) noexcept{
            auto& self=*static_cast<Seen*>(opaque);
            assert(self.wanted==r&&self.inventory);
            ++self.calls;
            const auto count=self.table?self.table->slots[0].count:self.inventory->get_craft_slot(0).count;
            assert(count==self.grain_before-self.calls);
            int out=0;
            if(self.dest==InventorySlots){
                for(std::size_t i=0;i<Inventory::k_panel_slot_count;++i)
                    if(const auto s=self.inventory->get_panel_slot(i);s.type==r->output_type)out+=s.count;
            }else{
                const auto s=self.dest==TableCursor?self.session->get_carried():self.inventory->get_carried_stack();
                assert(s.type==r->output_type);out=s.count;
            }
            assert(out==self.calls*r->output_count);
        }};
    }
};
int main(){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto& registry=Recipe_Registry::get_instance();
    auto& blocks=Block_Registry::get_instance();
    const auto type=[&](const char* name){const auto t=blocks.get_block_id(name);assert(t);return B(t);};
    const auto slot=[](Inventory& v,std::size_t i)->Item_Stack&{return *v.get_panel_slot_mutable(i);};
    const auto by_name=[&](const std::string& name)->const Recipe&{
        for(const auto& r:registry.entries())if(r.name==name)return r;
        assert(false);std::abort();
    };
    const auto& shelf=by_name("bookshelf");
    const auto oak=type("Oak Planks"),book=type("Book");
    const auto stocks=[&](Inventory& bag){bag.set_mode(Game_Mode::Survival);slot(bag,28)={oak,6};slot(bag,32)={book,3};};
    for(bool quick:{false,true}){
        Inventory bag;stocks(bag);
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);Container_Session ui;ui.open(table);
        Seen check{&shelf,&ui,&bag,&table,quick?Seen::InventorySlots:Seen::TableCursor,quick?2:1};
        assert(Workbench_Arrangement::prepare(shelf,bag,table.slots)&&check.calls==0);
        assert(ui.peek_crafting_output().type==shelf.output_type&&check.calls==0);
        if(quick){for(auto& i:table.slots)i.count=2;ui.quick_move(ui.get_output_slot_index(),bag,nullptr,check.monitor());}
        else ui.click_slot(ui.get_output_slot_index(),bag,nullptr,false,check.monitor());
        assert(check.calls==(quick?2:1)&&ui.peek_crafting_output().is_empty());
        if(quick)ui.quick_move(ui.get_output_slot_index(),bag,nullptr,check.monitor());
        else ui.click_slot(ui.get_output_slot_index(),bag,nullptr,false,check.monitor());
        assert(check.calls==(quick?2:1));
    }
    {
        Inventory bag;stocks(bag);
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);Container_Session ui;ui.open(table);
        Seen forbidden{&shelf,&ui,&bag,&table,Seen::TableCursor,1};
        table.slots[0]={B::Stone,1};
        ui.click_slot(0,bag,nullptr,false,forbidden.monitor()); // input click never notifies
        assert(ui.has_carried()&&forbidden.calls==0);
        assert(Workbench_Arrangement::prepare(shelf,bag,table.slots)); // directly bypass UI cursor guard to test normal output owner
        ui.click_slot(ui.get_output_slot_index(),bag,nullptr,false,forbidden.monitor());
        assert(forbidden.calls==0&&ui.get_carried().type==B::Stone&&ui.peek_crafting_output().type==Bookshelf::block);
        for(std::size_t i=0;i<Inventory::k_panel_slot_count;++i)slot(bag,i)={B::Stone,64};
        ui.quick_move(ui.get_output_slot_index(),bag,nullptr,forbidden.monitor());
        assert(forbidden.calls==0&&table.slots[0].count==1&&ui.peek_crafting_output().type==Bookshelf::block);
    }
    const auto fill_personal=[&](Inventory& bag,int n){
        bag.set_mode(Game_Mode::Survival);
        for(std::size_t i:{0u,2u}){bag.set_carried_stack({oak,n});bag.click_craft_slot(i);}
    };
    for(bool quick:{false,true}){
        Inventory bag;fill_personal(bag,quick?2:1);
        assert(bag.matching_craft_recipe());
        Seen check{bag.matching_craft_recipe(),nullptr,&bag,nullptr,quick?Seen::InventorySlots:Seen::PersonalCursor,quick?2:1};
        if(quick)bag.quick_craft_output(check.monitor());else bag.click_craft_output(check.monitor());
        assert(check.calls==(quick?2:1)&&bag.peek_craft_output().is_empty());
    }
    {
        Inventory bag;fill_personal(bag,1);
        Seen forbidden{bag.matching_craft_recipe(),nullptr,&bag,nullptr,Seen::PersonalCursor,1};
        bag.set_carried_stack({B::Stone,1});bag.click_craft_output(forbidden.monitor());
        assert(forbidden.calls==0&&bag.get_craft_slot(0).count==1);
        for(std::size_t i=0;i<Inventory::k_panel_slot_count;++i)slot(bag,i)={B::Stone,64};
        bag.quick_craft_output(forbidden.monitor());
        assert(forbidden.calls==0&&bag.get_craft_slot(0).count==1);
    }
    const auto survey=[](){Item_Stack st{k_filled_survey_map,1};st.survey_id=38;return st;};
    for(bool quick:{false,true}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);Container_Session ui;ui.open(table);
        Seen no_recipe{&shelf,&ui,&bag,&table,Seen::TableCursor,0};
        table.slots[0]=survey();table.slots[1]={k_blank_survey_map,1};
        assert(ui.peek_crafting_output().survey_id==38);
        if(quick)ui.quick_move(ui.get_output_slot_index(),bag,nullptr,no_recipe.monitor());
        else ui.click_slot(ui.get_output_slot_index(),bag,nullptr,false,no_recipe.monitor());
        assert(no_recipe.calls==0&&table.slots[0].survey_id==38&&table.slots[1].is_empty());
    }
    for(bool quick:{false,true}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.set_carried_stack(survey());bag.click_craft_slot(0);
        bag.set_carried_stack({k_blank_survey_map,1});bag.click_craft_slot(1);
        Seen no_recipe{&shelf,nullptr,&bag,nullptr,Seen::PersonalCursor,0};
        assert(bag.peek_craft_output().survey_id==38);
        if(quick)bag.quick_craft_output(no_recipe.monitor());else bag.click_craft_output(no_recipe.monitor());
        assert(no_recipe.calls==0&&bag.get_craft_slot(0).survey_id==38&&bag.get_craft_slot(1).is_empty());
    }
    std::cout<<"PASS commit notice after payment/issuance per real normal or shift craft, no notice for blocked/empty/input/arranged/survey-copy paths (2x2 and actual workbench).\n";
}
