#include "world/enchanting/Anvil.h"
#include "world/enchanting/Water_Call.h"
#include "world/fishing/Fishing_Line.h"
#include "world/crafting/Recipe.h"
#include <cassert>
#include <limits>
#include <iostream>
#include <string_view>

using B=Block_Types;
using K=Enchanting::Kind;
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    const auto item=[&](B id,const char* name,int durability=0,Armor_Slot slot=Armor_Slot::None){
        auto& p=m_properties[unsigned(id)];p.name=name;p.max_durability=durability;p.armor_slot=slot;
    };
    item(B::Bow,"Bow",384);item(B::Fishing_Rod,"Fishing Rod",64);
    item(static_cast<B>(92),"Iron Pickaxe",250);item(B::Iron_Helmet,"Iron Helmet",165,Armor_Slot::Head);
    item(B::Book,"Book");item(B::Enchanted_Book,"Enchanted Book");item(B::Lapis_Lazuli,"Lapis Lazuli");
    item(B::Arrow,"Arrow");item(B::White_Wool,"White Wool");
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}

int main() {
    using P=Fishing_Line::Phase;
    using E=Fishing_Line::Event;
    constexpr auto max_unsigned=std::numeric_limits<unsigned>::max();
    static_assert(Water_Call::wait_ticks(max_unsigned,0)==max_unsigned);
    static_assert(Water_Call::wait_ticks(max_unsigned,3)==max_unsigned/2+1);
    static_assert(Fishing_Line::bite_ticks==24);
    assert(std::string_view(Water_Call::roman(3))=="III");
    const auto pool=[](glm::ivec3 p)->std::optional<Fishing_Line::Cell>{
        if(p.y==0||p.y==-1)return Fishing_Line::Cell{true,false,.952f,true};
        return Fishing_Line::Cell{};
    };
    const glm::vec3 eye{.5f,3.f,.5f};
    for(unsigned base=100;base<=600;++base){
        assert(Water_Call::wait_ticks(base,-1)==base&&Water_Call::wait_ticks(base,4)==base);
        constexpr unsigned percent[]={100,80,65,50};
        for(int level=0;level<=3;++level){
            const auto expected=(base*percent[level]+99)/100;
            assert(Water_Call::wait_ticks(base,level)==expected);
            for(int slot:{0,Fishing_Line::offhand_slot}){
                auto line=Fishing_Line::cast(eye,glm::normalize(glm::vec3(1,-.5f,0)),slot,level);
                const bool off=slot==Fishing_Line::offhand_slot;
                assert(line.offhand()==off);
                assert(line.still_held(0,off?B::Air:B::Fishing_Rod,off?B::Fishing_Rod:B::Air,level));
                assert(!line.still_held(off?0:1,off?B::Air:B::Fishing_Rod,off?B::Air:B::Fishing_Rod,level));
                assert(!line.still_held(0,off?B::Air:B::Fishing_Rod,off?B::Fishing_Rod:B::Air,(level+1)%4));
                unsigned draws=0;
                const auto wait=[&]{++draws;return base;};
                for(int i=0;i<96&&line.phase==P::Flying;++i)
                    assert(line.tick(eye,pool,wait,false).has_value());
                assert(line.phase==P::Floating&&line.timer==expected&&draws==1);
                auto rainy=line;
                for(unsigned i=1;i<expected;++i)assert(line.tick(eye,pool,wait,false)==E::None);
                assert(line.tick(eye,pool,wait,false)==E::Nibble&&line.timer==24&&line.open_at_bite&&draws==1);
                for(unsigned i=1;i<24;++i)assert(line.tick(eye,pool,wait,false)==E::None);
                assert(line.tick(eye,pool,wait,false)==E::Missed&&line.timer==expected&&draws==2);
                const auto expected_without_rain=expected;
                unsigned actual_weather_ticks=0,units=0;
                do {
                    assert(rainy.tick(eye,pool,wait,true));
                    units+=1u+unsigned(rainy.age%4==0);
                    ++actual_weather_ticks;
                } while(rainy.phase!=P::Bite);
                assert(units>=expected_without_rain&&units<=expected_without_rain+1);
                assert(actual_weather_ticks<expected_without_rain&&rainy.timer==24&&draws==2);
            }
        }
    }
    using namespace Enchanting;
    Item_Stack rod{B::Fishing_Rod,1,17},book{B::Book,1};
    assert(supports(K::Water_Call,rod)&&supports(K::Water_Call,book));
    for(const auto id:{B::Bow,B::Iron_Helmet,B::Arrow,static_cast<B>(92)}){
        assert(!supports(K::Water_Call,Item_Stack{id,1}));
    }
    auto illegal=rod;
    illegal.enchant_water_call=4;
    assert(!supports(K::Water_Call,illegal)&&!Anvil::target(illegal));
    illegal=Item_Stack{B::Bow,1};illegal.enchant_water_call=3;
    assert(!Anvil::target(illegal)&&!Anvil::donor(illegal));
    uint32_t seed=1;
    Offer chosen;
    const auto get_offer=[&](const Item_Stack& item,int tier)->Offer{
        for(seed=1;seed<8192;++seed){
            auto result=offers(item,tier,seed);
            if(result[2].available&&result[2].kind==K::Water_Call)return result[2];
        }
        assert(false);return {};
    };
    chosen=get_offer(book,2);
    assert(chosen.level==3&&chosen.lapis_cost==3&&chosen.xp_cost==3);
    Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(50));
    Item_Stack lapis{B::Lapis_Lazuli,3};
    const auto xp=inv.total_xp();
    assert(!purchase(book,lapis,inv,2,seed,2,seed-1,chosen)&&xp==inv.total_xp()&&lapis.count==3);
    assert(purchase(book,lapis,inv,2,seed,2,seed,chosen));
    assert(book.type==B::Enchanted_Book&&book.enchant_water_call==3&&inv.xp_level()==47&&lapis.is_empty());
    rod.enchant_mending=1;
    const auto offered=Anvil::offer(rod,book);
    assert(offered.cost==3&&offered.donor_count==1&&offered.result.type==B::Fishing_Rod);
    assert(offered.result.damage==17&&offered.result.enchant_mending==1&&offered.result.enchant_water_call==3);
    assert(Anvil::offer(Item_Stack{B::Bow,1},book).result.is_empty());
    auto direct=Item_Stack{B::Fishing_Rod,1};
    chosen=get_offer(direct,1);
    assert(chosen.level==2);
    Item_Stack refill{B::Lapis_Lazuli,3};
    assert(purchase(direct,refill,inv,1,seed,2,seed,chosen)&&direct.enchant_water_call==2);
    assert(apply(book,K::Strong_Draw,3));
    assert(book.enchant_water_call==3&&book.enchant_bow_force==3);
    std::cout<<"Water Call PASS: 4008 hand/level/draw paths, weather, miss and 24-tick bite; real tier I/II purchase and anvil policies\n";
}
