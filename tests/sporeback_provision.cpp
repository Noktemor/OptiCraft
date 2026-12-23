#include "mobs/Sporeback_Provision.h"
#include "entities/player/Bowl_Meals.h"
#include "core/game/Familiar_Item_Names.h"
#include <string_view>
#include <cassert>
#include <iostream>

using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(k_max_block_types);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry registry;return registry;}
const Block_Properties& Block_Registry::get_properties(Block_Types type)const{return m_properties.at(static_cast<Block_ID>(type));}
const Block_Properties& Block_Registry::get_properties(Block_ID type)const{return m_properties.at(type);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

static auto& selected(Inventory& inv){return *inv.get_panel_slot_mutable(
    Inventory::k_panel_storage_slots+static_cast<size_t>(inv.get_selected_index()));}
static bool gather(Inventory& inv){return Sporeback_Provision::fill_bowl(inv,true,true,true,true);}
static int count(const Inventory& inv,B item){
    int n=0;
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i){
        auto slot=inv.get_panel_slot(i);
        if(slot.type==item)n+=slot.count;
    }
    return n;
}
int main(){
    for(unsigned i=0;i<16;++i)
        assert(Sporeback_Provision::eligible(i&1,i&2,i&4,i&8) == (i==15));
    const_cast<Block_Properties&>(get_block_props(B::Wooden_Bowl)).name="Wooden Bowl";
    const_cast<Block_Properties&>(get_block_props(B::Mushroom_Stew)).name="Mushroom Stew";
    static_assert(Bowl_Meals::is_meal(B::Mushroom_Stew));
    static_assert(static_cast<unsigned>(B::Mushroom_Stew)==1088);
    static_assert(std::string_view(Familiar_Item_Names::key(B::Mushroom_Stew))=="block.mushroom_stew");
    static_assert(std::string_view(Familiar_Item_Names::key(B::Forest_Stew))=="block.forest_stew");
    static_assert(std::string_view(Familiar_Item_Names::key(k_blank_survey_map))=="survey.empty");
    static_assert(std::string_view(Familiar_Item_Names::key(k_filled_survey_map))=="survey.title");
    static_assert(!Familiar_Item_Names::key(B::Milk_Bucket));
    assert(max_stack_for(B::Mushroom_Stew)==1);
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    selected(bag)={B::Wooden_Bowl,3};
    *bag.get_panel_slot_mutable(0)={B::Wooden_Bowl,8};
    auto untouched=[&]{assert(selected(bag).type==B::Wooden_Bowl&&selected(bag).count==3&&count(bag,B::Mushroom_Stew)==0);};
    assert(!Sporeback_Provision::fill_bowl(bag,false,true,true,true));untouched();
    assert(!Sporeback_Provision::fill_bowl(bag,true,false,true,true));untouched();
    assert(!Sporeback_Provision::fill_bowl(bag,true,true,false,true));untouched();
    assert(!Sporeback_Provision::fill_bowl(bag,true,true,true,false));untouched();
    selected(bag).custom_name="Trail bowl";
    assert(!gather(bag));untouched();assert(selected(bag).custom_name=="Trail bowl");
    selected(bag).custom_name.clear();selected(bag).damage=1;
    assert(!gather(bag));untouched();assert(selected(bag).damage==1);
    selected(bag).damage=0;
    bag.set_mode(Game_Mode::Creative);assert(!gather(bag));untouched();
    bag.set_mode(Game_Mode::Survival);
    assert(gather(bag)&&selected(bag).count==2&&count(bag,B::Wooden_Bowl)==10&&count(bag,B::Mushroom_Stew)==1);
    assert(bag.get_panel_slot(0).count==8);
    selected(bag)={B::Stone,1};assert(!gather(bag));

    Inventory full;full.set_mode(Game_Mode::Survival);
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*full.get_panel_slot_mutable(i)={B::Stone,64};
    selected(full)={B::Wooden_Bowl,2};
    assert(!gather(full)&&selected(full).count==2&&count(full,B::Mushroom_Stew)==0);
    selected(full).count=1;
    assert(gather(full)&&selected(full).type==B::Mushroom_Stew&&selected(full).count==1&&count(full,B::Mushroom_Stew)==1);
    assert(!gather(full)&&count(full,B::Mushroom_Stew)==1);
    int calories_committed=0;
    auto cannot_eat=[&]{++calories_committed;return false;};
    auto can_eat=[&]{++calories_committed;return true;};
    assert(!Bowl_Meals::consume(full,B::Mushroom_Stew,cannot_eat)&&selected(full).type==B::Mushroom_Stew&&calories_committed==1);
    assert(Bowl_Meals::consume(full,B::Mushroom_Stew,can_eat)&&selected(full).type==B::Wooden_Bowl&&calories_committed==2);
    assert(!Bowl_Meals::consume(full,B::Mushroom_Stew,can_eat)&&selected(full).type==B::Wooden_Bowl&&calories_committed==2);
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)
        if(i!=Inventory::k_panel_storage_slots+static_cast<size_t>(full.get_selected_index()))
            assert(full.get_panel_slot(i).type==B::Stone&&full.get_panel_slot(i).count==64);
    std::cout<<"PASS Sporeback adult/living/species/Survival gates, selected bowl metadata, full-bag exact exchange, one-serving capacity and existing meal container callback\n";
}
