#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Hopper.h"
#include <cassert>
#include <sstream>

Block_Registry::Block_Registry(){
    m_properties.resize(k_max_block_types);
    for(auto b:{Block_Types::Stone,static_cast<Block_Types>(82),Block_Types::Rift_Coffer,Block_Types::Torch,k_blank_survey_map,k_filled_survey_map})
        m_properties[unsigned(b)].name="Known";
    m_properties[unsigned(static_cast<Block_Types>(82))].max_durability=240;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(Block_Types)const{return nullptr;}
float Smelting_Registry::get_fuel_time(Block_Types)const{return 0;}
int main(){
    using B=Block_Types;
    std::array<Item_Stack,Coffer_Payload::slots> original{};
    original[1]={B::Stone,37};
    original.back()={static_cast<B>(82),1,42};original.back().enchant_efficiency=3;original.back().custom_name="Miner";
    Item_Stack packed;assert(Coffer_Payload::pack(original,packed)&&packed.coffer&&max_stack_for(packed.type)==1);
    auto invalid=original;invalid[0]=packed;Item_Stack preserved=packed;
    assert(!Coffer_Payload::pack(invalid,preserved)&&preserved.coffer==packed.coffer);
    std::ostringstream hex;Coffer_Payload::write_hex(hex,packed);
    Item_Stack read{B::Rift_Coffer,1};assert(Coffer_Payload::read_hex(hex.str(),read)&&Coffer_Payload::equal(packed,read));
    assert(!Coffer_Payload::read_hex(hex.str()+"00",read)&&Coffer_Payload::equal(packed,read));
    assert(!Coffer_Payload::read_hex("00",read));
    std::array<Item_Stack,Coffer_Payload::slots> restored{};
    assert(Coffer_Payload::unpack(read,restored)&&restored[1].count==37);
    assert(Item_Stack_Transfer::same(restored.back(),original.back()));
    Inventory first;assert(first.try_add_stack_exact(packed));
    auto invbytes=World_Transaction::Inventory_Codec::capture(first);
    Inventory stage;assert(invbytes&&World_Transaction::Inventory_Codec::restore(stage,*invbytes));
    assert(Coffer_Payload::equal(stage.get_hotbar_slot(0),packed));
    first.swap_offhand();
    Inventory reload;reload.deserialize(first.serialize());
    reload.swap_offhand();assert(Coffer_Payload::equal(reload.get_hotbar_slot(0),packed));
    reload.set_mode(Game_Mode::Creative);
    assert(!reload.place_selected_coffer([](const auto&){return false;})&&!reload.get_hotbar_slot(0).is_empty());
    assert(reload.place_selected_coffer([&](const auto& item){return Coffer_Payload::equal(item,packed);}));
    assert(reload.get_hotbar_slot(0).is_empty());
    auto normal=Block_Entity::make(Block_Entity_Type::Chest);
    auto coffer=Block_Entity::make(Block_Entity_Type::Rift_Coffer);
    read=packed;assert(!Hopper::insert_one(read,coffer,0,coffer.slots.size()));
    assert(Hopper::insert_one(read,normal,0,normal.slots.size()));
    assert(read.is_empty()&&Coffer_Payload::equal(normal.slots[0],packed));
    assert(stage.get_hotbar_slot(0).coffer);
    Container_Session session;session.open(coffer);
    session.quick_move(coffer.slots.size()+Inventory::k_panel_hotbar_start,stage);
    assert(coffer.slots[0].is_empty()&&stage.get_hotbar_slot(0).coffer);
    Item_Stack surveyed{k_filled_survey_map,1};surveyed.survey_id=19;
    Item_Stack other=surveyed;other.survey_id=20;
    assert(!Item_Stack_Transfer::same(surveyed,other));
    assert(!World_Transaction::item_bytes({k_filled_survey_map,1}));
    const auto bytes=World_Transaction::item_bytes(surveyed);assert(bytes);
    const auto from_binary=World_Transaction::item_state(*bytes);
    assert(from_binary&&from_binary->survey_id==19);
    auto map_coffer=original;map_coffer[0]=surveyed;
    assert(Coffer_Payload::pack(map_coffer,packed)&&Coffer_Payload::unpack(packed,restored)&&restored[0].survey_id==19);
    Inventory inv;
    assert(!inv.try_add_stack_exact({k_filled_survey_map,1}));
    assert(inv.try_add_stack_exact(surveyed));
    Inventory saved_invh; saved_invh.deserialize(inv.serialize());
    assert(saved_invh.get_hotbar_slot(0).survey_id==19);
    inv.swap_offhand();
    Inventory saved_offhand; saved_offhand.deserialize(inv.serialize());
    assert(saved_offhand.offhand().survey_id==19);
    assert(Hopper::insert_one(surveyed,normal,1,normal.slots.size())&&normal.slots[1].survey_id==19);
    Inventory dual;
    dual.set_mode(Game_Mode::Survival);
    assert(dual.try_add(B::Torch,2)==2);
    dual.swap_offhand();
    const auto pick=static_cast<B>(82);
    assert(dual.try_add(pick,1)==1);
    unsigned placements=0;
    assert(!dual.use_offhand_after_commit(B::Torch,[&]{return false;}));
    assert(dual.offhand().count==2&&dual.get_selected_block()==pick);
    assert(dual.use_offhand_after_commit(B::Torch,[&]{++placements;return true;}));
    assert(dual.offhand().count==1&&dual.get_selected_stack().damage==0&&placements==1);
    assert(dual.use_offhand_after_commit(B::Torch,[&]{++placements;return true;}));
    assert(dual.offhand().is_empty()&&!dual.use_offhand_after_commit(B::Torch,[&]{++placements;return true;}));
    assert(placements==2&&dual.get_selected_block()==pick);
}
