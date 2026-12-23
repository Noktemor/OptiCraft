#include "entities/animals/Pig_Boost.h"
#include "entities/animals/Pig_Ride.h"
#include "entities/player/Inventory.h"
#include "world/crafting/Recipe.h"
#include <cassert>
#include <cmath>
#include <iostream>

using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    m_properties[unsigned(B::Root_Guide)].name="Root Guide";
    m_properties[unsigned(B::Carrot)].name="Carrot";
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}

int main(){
    Pig_Boost::Pulse pulse;
    assert(!pulse.active()&&pulse.advance(true).scale==1.f);
    assert(pulse.start()&&pulse.active()&&!pulse.start());
    float before=1.f,peak=0.f,blocks=0.f;
    for(unsigned n=1;n<=80;++n){
        const auto step=pulse.advance(true);
        assert(step.tick==n&&!step.cancelled&&step.ended==(n==80));
        assert(step.scale>=1.f&&step.scale<=1.6f);
        assert(n<=40?step.scale>=before:step.scale<=before);
        assert(pulse.active()==(n<80));
        if(n<80)assert(!pulse.start()); // a new edge cannot restart it
        before=step.scale;peak=std::max(peak,step.scale);
        blocks+=3.f*step.scale*.05f;
    }
    assert(std::abs(peak*Pig_Ride::drive_speed-4.8f)<.0001f);
    assert(std::abs(blocks-16.79925f)<.0001f);
    for(unsigned n=0;n<200;++n)assert(pulse.advance(true).scale==1.f);
    assert(pulse.start()&&pulse.advance(false).cancelled&&!pulse.active());
    assert(pulse.advance(true).scale==1.f);
    assert(pulse.start());pulse.cancel();
    assert(pulse.advance(true).scale==1.f);

    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto& guide=*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    auto& named=*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1);
    auto& backpack=*inv.get_panel_slot_mutable(0);
    auto& modified=*inv.get_panel_slot_mutable(1);
    guide={B::Carrot,1};inv.swap_offhand();
    guide={B::Root_Guide,1};guide.custom_name="My field guide";
    named={B::Carrot,1};named.custom_name="First Carrot";
    modified={B::Carrot,1,3};
    unsigned admitted=0;
    const auto try_use=[&] {
        return inv.use_plain_fuel_after_commit(B::Root_Guide,B::Carrot,[&]{
            ++admitted;return pulse.start();
        });
    };
    assert(!try_use()&&admitted==0&&inv.offhand().count==1&&named.count==1&&modified.count==1);
    // The commit must not observe a partially paid inventory on either failure or success.
    backpack={B::Carrot,2};
    assert(!inv.use_plain_fuel_after_commit(B::Root_Guide,B::Carrot,[&]{assert(backpack.count==2);return false;}));
    assert(backpack.count==2);
    inv.set_mode(Game_Mode::Creative);
    assert(!try_use()&&admitted==0);
    inv.set_mode(Game_Mode::Survival);
    assert(try_use()&&admitted==1&&backpack.count==1&&guide.custom_name=="My field guide");
    assert(!try_use()&&admitted==2&&backpack.count==1);
    for(unsigned n=0;n<80;++n)pulse.advance(true);
    assert(try_use()&&admitted==3&&backpack.is_empty());
    pulse.cancel();
    assert(!try_use()&&admitted==3&&inv.offhand().count==1&&named.custom_name=="First Carrot");
    guide={B::Stone,1};backpack={B::Carrot,2};
    assert(!try_use()&&backpack.count==2);
    std::cout<<"80 ticks, 4.8 peak, 16.7992 blocks dry reference; atomic plain-carrot ownership PASS\n";
}
