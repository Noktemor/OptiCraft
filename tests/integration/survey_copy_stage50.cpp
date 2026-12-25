#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "world/survey/Survey_Copy.h"
#include "world/survey/Survey_Map.h"
#include <cassert>
#include <iostream>
#include <sstream>

using B=Block_Types;
Item_Stack blank(){return {k_blank_survey_map,1};}
void hand_to_craft(Inventory& inventory,std::size_t panel,std::size_t craft,const Item_Stack& item){
    assert(inventory.get_carried_stack().is_empty());
    *inventory.get_panel_slot_mutable(panel)=item;
    inventory.click_panel_slot(panel);
    inventory.click_craft_slot(craft);
    assert(inventory.get_carried_stack().is_empty());
}
unsigned clones(const Inventory& bag,uint32_t id){
    unsigned found=0;
    for(std::size_t i=0;i<bag.get_panel_slot_count();++i){
        const auto s=bag.get_panel_slot(i);
        if(s.type==k_filled_survey_map&&s.survey_id==id)found+=s.count;
    }
    return found;
}
int main(){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    Survey_Map::Store world_maps;
    auto* map=world_maps.try_create(0,-211,33);assert(map);
    const auto id=map->id;
    Item_Stack original{k_filled_survey_map,1};
    original.survey_id=id;original.custom_name="Coast log";

    Inventory bag;
    hand_to_craft(bag,0,3,original);
    hand_to_craft(bag,0,0,blank());
    assert(bag.peek_craft_output().survey_id==id&&bag.peek_craft_output().custom_name==original.custom_name);
    *bag.get_panel_slot_mutable(1)={B::Stone,1};
    bag.click_panel_slot(1);
    bag.click_craft_output();
    assert(bag.get_craft_slot(0).type==k_blank_survey_map&&bag.get_carried_stack().type==B::Stone);
    bag.click_panel_slot(1);bag.click_craft_output();
    assert(bag.get_craft_slot(0).is_empty()&&bag.get_craft_slot(3).survey_id==id);
    assert(bag.get_carried_stack().survey_id==id);
    bag.click_panel_slot(2);

    hand_to_craft(bag,0,1,blank());
    hand_to_craft(bag,0,2,blank());
    bag.quick_craft_output();
    assert(bag.get_craft_slot(1).is_empty()&&bag.get_craft_slot(2).is_empty());
    assert(bag.get_craft_slot(3).survey_id==id&&clones(bag,id)==3&&world_maps.size()==1);

    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    Container_Session craft;craft.open(table);
    table.slots[8]=original;table.slots[1]=blank();table.slots[4]=blank();
    assert(craft.peek_crafting_output().survey_id==id);
    craft.click_slot(craft.get_output_slot_index(),bag);
    craft.click_slot(craft.get_output_slot_index(),bag); // cursor occupied by nonstackable copy
    assert(craft.get_carried().survey_id==id&&table.slots[1].is_empty()&&table.slots[4].type==k_blank_survey_map);
    craft.click_slot(table.slots.size()+4,bag); // put copy in the player's inventory
    assert(craft.get_carried().is_empty()&&clones(bag,id)==4);
    craft.quick_move(craft.get_output_slot_index(),bag);
    assert(table.slots[4].is_empty()&&table.slots[8].survey_id==id&&clones(bag,id)==5);

    Inventory full;
    for(std::size_t s=0;s<full.get_panel_slot_count();++s)*full.get_panel_slot_mutable(s)={B::Stone,64};
    table.slots[0]=blank();table.slots[3]=blank();table.slots[5]={B::Paper,1};
    assert(craft.peek_crafting_output().is_empty());
    table.slots[5]={};
    craft.quick_move(craft.get_output_slot_index(),full);
    assert(table.slots[0].type==k_blank_survey_map&&table.slots[3].type==k_blank_survey_map);
    *full.get_panel_slot_mutable(9)={};
    craft.quick_move(craft.get_output_slot_index(),full);
    assert(clones(full,id)==1&&table.slots[0].is_empty()&&table.slots[3].type==k_blank_survey_map&&table.slots[8].survey_id==id);

    Inventory almost_full;
    hand_to_craft(almost_full,0,0,original);
    hand_to_craft(almost_full,0,3,blank());
    for(std::size_t s=0;s<almost_full.get_panel_slot_count();++s)*almost_full.get_panel_slot_mutable(s)={B::Stone,64};
    almost_full.quick_craft_output();
    assert(almost_full.get_craft_slot(3).type==k_blank_survey_map&&almost_full.get_craft_slot(0).survey_id==id);

    std::stringstream map_file;
    assert(Survey_Map::Store::survey(*map,0,-211,33,Survey_Map::scan_width*Survey_Map::scan_width,
                                    [](int,int){return 0xff83a16cu;}));
    assert(world_maps.save(map_file));
    Survey_Map::Store loaded;
    assert(loaded.open(map_file)&&loaded.stage_id()==id+1&&loaded.size()==1);
    Inventory reopened;reopened.deserialize(bag.serialize());
    assert(clones(reopened,id)==5&&reopened.get_craft_slot(3).survey_id==id);
    assert(loaded.find(reopened.get_craft_slot(3).survey_id)->colors==map->colors);
    for(std::size_t i=0;i<bag.get_panel_slot_count();++i){
        const auto s=reopened.get_panel_slot(i);
        if(s.type==k_filled_survey_map)assert(loaded.find(s.survey_id)->colors==map->colors);
    }
    std::cout<<"PASS inventory and table, manual/shift copy, full destinations, no new map IDs, shared exploration and save/reload"<<std::endl;
}
