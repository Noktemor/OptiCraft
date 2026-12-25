#include "world/combat/Shield_Guard.h"
#include "entities/player/Bowl_Meals.h"
#include "world/storage/Inventory_Codec.h"
#include "world/crafting/Recipe.h"
#include <cassert>
#include <limits>

using B=Block_Types;
using Codec=World_Transaction::Inventory_Codec;

Block_Registry::Block_Registry(){
    m_properties.resize(1060);
    m_properties[1055].name="Wooden Bowl";
    m_properties[1056].name="Forest Stew";
    m_properties[1057].name="Fish Chowder";
    m_properties[812].name="Banded Shield";
    m_properties[812].max_durability=336;
    m_properties[77].name="Stick";
    auto& helmet=m_properties[static_cast<unsigned>(B::Iron_Helmet)];
    helmet.name="Iron Helmet";helmet.armor_slot=Armor_Slot::Head;helmet.max_durability=165;

}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}

int main(){
    {
        Inventory full;full.set_mode(Game_Mode::Survival);
        for(size_t i=0;i<full.get_panel_slot_count();++i)
            *full.get_panel_slot_mutable(i)={B::Stick,64};
        auto* chosen=full.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        *chosen={B::Forest_Stew,1};
        assert(max_stack_for(B::Forest_Stew)==1&&max_stack_for(B::Fish_Chowder)==1);
        assert(!Bowl_Meals::consume(full,B::Forest_Stew,[]{return false;}));
        assert(chosen->type==B::Forest_Stew&&chosen->count==1);
        unsigned eaten=0;assert(Bowl_Meals::consume(full,B::Forest_Stew,[&]{++eaten;return true;}));
        assert(chosen->type==B::Wooden_Bowl&&chosen->count==1&&eaten==1);
        assert(!Bowl_Meals::consume(full,B::Forest_Stew,[&]{++eaten;return true;})&&eaten==1);
        *chosen={B::Fish_Chowder,1};
        assert(Bowl_Meals::consume(full,B::Fish_Chowder,[&]{++eaten;return true;}));
        assert(chosen->type==B::Wooden_Bowl&&chosen->count==1&&eaten==2);
        const auto snap=Codec::capture(full);
        Inventory restored;assert(snap&&Codec::restore(restored,*snap)&&restored.get_selected_stack().type==B::Wooden_Bowl);
    }
    const auto recoil=Shield_Guard::recoil_velocity({3,9,4});
    assert(std::abs(recoil.x-3.6f)<.001f&&recoil.y==0.f&&std::abs(recoil.z-4.8f)<.001f);
    assert(Shield_Guard::recoil_velocity({0,5,0})==glm::vec3(0));
    assert(Shield_Guard::recoil_velocity({-2,0,0})==glm::vec3(-6,0,0));
    Shield_Guard guard;
    using Hand=Shield_Guard::Hand;
    const glm::vec3 north{0,0,-1},front{1,0,-2},back{-1,0,2};
    for(unsigned i=0;i<Shield_Guard::raise_ticks-1;++i){
        guard.update(Hand::Main,0);
        assert(!guard.blocks(north,front));
    }
    guard.update(Hand::Main,0);
    assert(guard.blocks(north,front)&&!guard.blocks(north,back)&&!guard.blocks(north,{1,0,0}));
    assert(!guard.blocks(north,{0,0,0})&&!guard.blocks(north,{0,0,std::numeric_limits<float>::infinity()}));
    guard.update(Hand::Main,1);assert(!guard.active());
    for(unsigned i=0;i<Shield_Guard::raise_ticks;++i)guard.update(Hand::Off,1);
    assert(guard.active());guard.reset();assert(!guard.active()&&guard.progress()==0);
    assert(Shield_Guard::wear(2)==0&&Shield_Guard::wear(3)==4&&Shield_Guard::wear(12)==13);
    for(unsigned i=0;i<Shield_Guard::raise_ticks;++i)guard.update(Hand::Off,1);
    assert(guard.active());guard.disable_by_axe();assert(guard.disabled_ticks()==100&&!guard.active());
    for(unsigned tick=0;tick<99;++tick){
        guard.reset();guard.update(tick%2?Hand::Main:Hand::Off,int(tick%9));
        assert(!guard.active()&&!guard.blocks(north,front)&&guard.progress()==0);
        guard.advance_tick();
    }
    assert(guard.disabled_ticks()==1);guard.update(Hand::Main,2);assert(!guard.active());
    guard.advance_tick();assert(guard.disabled_ticks()==0);
    for(unsigned i=0;i<Shield_Guard::raise_ticks-1;++i){guard.update(Hand::Main,2);assert(!guard.active());}
    guard.update(Hand::Main,2);assert(guard.active()&&guard.blocks(north,front));
    guard.disable_by_axe();guard.clear();assert(guard.disabled_ticks()==0&&!guard.active());

    Inventory inv;
    inv.set_mode(Game_Mode::Survival);
    auto* selected=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    *selected={B::Banded_Shield,1,10};selected->custom_name="River guard";selected->enchant_protection=1;
    const auto old=Codec::capture(inv);assert(old&&old->starts_with("OCINV1"));
    inv.swap_offhand();
    assert(inv.get_selected_stack().is_empty()&&inv.offhand().type==B::Banded_Shield&&inv.offhand().damage==10);
    const auto snap=Codec::capture(inv);assert(snap&&snap->starts_with("OCINV2"));
    assert(!Codec::decode(snap->substr(0,snap->size()-1)));
    Inventory data;
    assert(Codec::restore(data,*snap)&&data.offhand().custom_name=="River guard"&&data.offhand().enchant_protection==1);
    Inventory human;
    human.set_mode(Game_Mode::Survival);
    human.deserialize(inv.serialize());
    assert(Codec::capture(human)==snap);
    assert(Codec::restore(data,*old)&&data.offhand().is_empty());
    assert(Codec::capture(data)==old);
    Inventory prep;
    prep.set_mode(Game_Mode::Survival);
    assert(prep.try_add(B::Stick,3)==3);
    const auto before=Codec::capture(prep);
    assert(!prep.prepare_craft_grid({B::Stick,B::Stick,B::Stick,B::Stick})&&Codec::capture(prep)==before);
    assert(prep.prepare_craft_grid({B::Air,B::Stick,B::Air,B::Stick}));
    assert(prep.get_craft_slot(1).type==B::Stick&&prep.get_craft_slot(3).count==1);
    assert(prep.get_selected_stack().count==1);
    assert(!prep.prepare_craft_grid({B::Stick,B::Air,B::Air,B::Air}));
    prep.return_craft_to_inventory();assert(prep.has_resource(B::Stick,3));
    inv.set_carried_stack({B::Stick,7});
    inv.click_offhand(false);
    assert(inv.offhand().type==B::Stick&&inv.offhand().count==7&&inv.get_carried_stack().type==B::Banded_Shield);
    inv.click_offhand(false);
    assert(inv.get_carried_stack().type==B::Stick&&inv.offhand().type==B::Banded_Shield);
    assert(!inv.damage_offhand(3)&&inv.offhand().damage==13);
    assert(inv.damage_offhand(323)&&inv.offhand().is_empty());

    Inventory wearer;
    Item_Stack helmet{B::Iron_Helmet,2,17};
    helmet.custom_name="Mine lamp";
    helmet.enchant_protection=2;
    assert(wearer.equip_armor_from(helmet)&&helmet.count==1&&helmet.damage==17);
    auto worn=wearer.get_armor_slot(0);
    assert(worn.count==1&&worn.type==B::Iron_Helmet&&worn.damage==17&&worn.custom_name=="Mine lamp"&&worn.enchant_protection==2);
    Item_Stack second{B::Iron_Helmet,1,31};
    assert(!wearer.equip_armor_from(second)&&second.count==1&&second.damage==31&&wearer.get_armor_slot(0).damage==17);
    Item_Stack stick{B::Stick,1};
    assert(!wearer.equip_armor_from(stick)&&stick.count==1);
    Inventory reloaded;
    reloaded.deserialize(wearer.serialize());
    assert(reloaded.get_armor_slot(0).custom_name=="Mine lamp"&&reloaded.get_armor_slot(0).enchant_protection==2);
    assert(!reloaded.equip_armor_from(helmet));
    Inventory free;
    assert(free.equip_armor_from(helmet)&&helmet.is_empty());
}
