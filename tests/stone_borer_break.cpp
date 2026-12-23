#include "world/structures/Stone_Borer_Nest.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/blocks/Broken_Block_Effects.h"
#include "world/blocks/Block_Interaction.h"

#include <cassert>
#include <iostream>
#include <utility>

using B=Block_Types;

Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    m_properties[92].tool_type=Tool_Type::Pickaxe;
    m_properties[92].max_durability=250;
    m_properties[123].tool_type=Tool_Type::Axe;
    m_properties[123].max_durability=250;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B type)const{return get_properties(static_cast<Block_ID>(type));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id);}

int main() {
    using Stone_Borer_Nest::decide;
    static_assert(Stone_Borer_Nest::block!=B::Stone);
    static_assert(Stone_Borer_Nest::disguise(Stone_Borer_Nest::block)==B::Stone);
    static_assert(Stone_Borer_Nest::disguise(B::Mossy_Stone)==B::Mossy_Stone);
    static_assert(decide(true,false).release&&decide(true,false).drop==B::Air);
    static_assert(!decide(true,true).release&&decide(true,true).drop==B::Stone);
    static_assert(!decide(false,false).release&&decide(false,false).drop==B::Air);
    static_assert(!decide(false,true).release&&decide(false,true).drop==B::Air);
    Item_Stack pick{static_cast<B>(92),1,0};
    Item_Stack axe{static_cast<B>(123),1,0};
    pick.enchant_silk_touch=axe.enchant_silk_touch=1;
    const auto check=[&](const auto& tool,bool harvest,uint8_t meta){
        return decide(true,Silk_Mining::captures(B::Stone,meta,tool,harvest));
    };
    assert(check(pick,true,0).drop==B::Stone&&!check(pick,true,0).release);
    assert(check(pick,false,0).drop==B::Air&&check(pick,false,0).release);
    assert(check(pick,true,1).release&&check(axe,true,0).release);
    pick.enchant_fortune=1;
    assert(check(pick,true,0).release);
    pick.enchant_fortune=0;pick.enchant_silk_touch=2;
    assert(check(pick,true,0).release);
    // A later mandatory notification can retry; this must never republish
    // the already consumed hatch flag or a creative companion event.
    Broken_Block_Event event;
    event.release_stone_borer=true;
    int releases=0,neighbour_attempts=0;
    const auto run=[&]{
        return Broken_Block_Effects::resume(event.effects_cursor,[&](unsigned phase) {
            if(phase==3&&std::exchange(event.release_stone_borer,false))++releases;
            if(phase==4&&++neighbour_attempts==1)return false;
            return true;
        });
    };
    assert(!run()&&releases==1&&event.effects_cursor==4);
    assert(run()&&releases==1&&!event.release_stone_borer);
    assert(!Broken_Block_Event{}.release_stone_borer);
    std::cout<<"Stone borer break PASS: one committed release, no hidden/duplicated drops; ordinary Stone via valid Gentle Mining\n";
}
