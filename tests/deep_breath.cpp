// Test the actual enchanting transaction, displayed anvil output and breath clock.
// Only the item registry fixture is synthetic; the air simulation is production.
#include "world/blocks/Container_Session.h"
#include "physics/Liquid_Physics.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
using B=Block_Types;
using K=Enchanting::Kind;

Block_Registry::Block_Registry() {
    m_properties.resize(1200);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
    for(B id:{B::Iron_Helmet,B::Leather_Helmet,B::Gold_Helmet,B::Diamond_Helmet}){
        auto& p=m_properties[static_cast<unsigned>(id)];p.max_durability=200;p.armor_slot=Armor_Slot::Head;
    }
    auto& b=m_properties[static_cast<unsigned>(B::Iron_Boots)];
    b.armor_slot=Armor_Slot::Feet;b.max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){ static Block_Registry r;return r; }
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

static Item_Stack purchased(B type,int level) {
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    inv.add_xp(Inventory::xp_required_for_level(50));
    Item_Stack item{type,1};item.custom_name="From the table";
    for (uint32_t start=0;start<5000;++start) {
        auto seed=start;auto offers=Enchanting::offers(item,2,seed);
        for(int i=0;i<3;++i) {
            const auto o=offers[i];
            if(o.kind!=K::Deep_Breath || !o.available || o.level!=level) continue;
            Item_Stack lapis{};
            assert(!Enchanting::purchase(item,lapis,inv,2,seed,i,start,o));
            assert(seed==start && item.enchant_deep_breath==0 && inv.xp_level()==50);
            lapis={B::Lapis_Lazuli,3};
            assert(Enchanting::purchase(item,lapis,inv,2,seed,i,start,o));
            assert(item.enchant_deep_breath==level && inv.xp_level()==50-o.xp_cost);
            assert(lapis.count==3-o.lapis_cost && item.custom_name=="From the table");
            return item;
        }
    }
    std::abort();
}

int main(){
    for(auto type:{B::Iron_Helmet,B::Leather_Helmet,B::Gold_Helmet,B::Diamond_Helmet})
        for(int l=1;l<=3;++l) assert(purchased(type,l).enchant_deep_breath==l);
    for(auto type:{B::Iron_Boots,B::Carved_Pumpkin,B::Stick}){
        assert(!Enchanting::supports(K::Deep_Breath,{type,1}));
        for(uint32_t seed=0;seed<100;++seed)
            for(const auto& o:Enchanting::offers({type,1},4,seed))assert(!o.available||o.kind!=K::Deep_Breath);
    }
    for(int level=1;level<=3;++level){
        auto donor=purchased(B::Book,level);assert(donor.type==B::Enchanted_Book);
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(20));
        auto anvil=Block_Entity::make(Block_Entity_Type::Anvil);
        anvil.slots[0]={B::Iron_Helmet,1};anvil.slots[0].custom_name="My helmet";anvil.slots[1]=donor;
        Container_Session s;s.open(anvil);auto token=s.remember_anvil_display();auto offer=s.anvil_offer();
        assert(offer.cost==level && s.take_displayed_anvil_output(inv,false,token));
        assert(s.get_carried().enchant_deep_breath==level && s.get_carried().custom_name=="My helmet");
        assert(anvil.slots[0].is_empty()&&anvil.slots[1].is_empty()&&inv.xp_level()==20-offer.cost);
        auto both=Anvil::offer(s.get_carried(),donor);
        if(level<3)assert(both.result.enchant_deep_breath==level+1);else assert(both.result.is_empty());
        assert(Anvil::offer({B::Iron_Boots,1},donor).result.is_empty());
    }
    const float base=Config::breath_max_seconds;
    for(int l=0;l<=3;++l){
        Liquid_Physics::Breath air;
        // 1/8s avoids ties around tick boundaries. At zero the next hit is in
        // real seconds, independent of the helmet or how the tick was split.
        const int ticks=int(8*base*(l+1));
        int events=0;
        for(int i=0;i<ticks;++i)events+=air.tick_with_helmet(.125f,true,base,l);
        assert(events==0&&std::abs(air.air)<.001f);
        // At levels where 1/3 is not exact, allow 1 ms of numeric slack.
        events+=air.tick_with_helmet(Config::drown_damage_interval+.001f,true,base,l);
        assert(events==1);
        events+=air.tick_with_helmet(2*Config::drown_damage_interval,true,base,l);
        assert(events==3);
        assert(air.tick_with_helmet(.5f,false,base,l)==0&&std::abs(air.air-Config::breath_refill_per_second*.5f)<.001f);
        Liquid_Physics::Breath overshoot;
        assert(overshoot.tick_with_helmet(base*(l+1)+2.25f,true,base,l)==2);
        assert(std::abs(overshoot.drown_timer-.25f)<.001f);
    }
    Liquid_Physics::Breath changing;
    changing.tick_with_helmet(10,true,base,0); assert(changing.air==5);
    changing.tick_with_helmet(0,true,base,3); assert(changing.air==5);
    changing.tick_with_helmet(4,true,base,3); assert(changing.air==4);
    changing.tick_with_helmet(0,true,base,0); assert(changing.air==4);
    assert(changing.tick_with_helmet(5,true,base,0)==1);
    std::cout<<"PASS: table purchases (4 helmets + books, I-III); real anvil pickup/XP; "
                "15/30/45/60 seconds, swaps, refill, and unchanged empty-air damage interval.\n";
}
