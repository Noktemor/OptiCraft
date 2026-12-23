#include "world/enchanting/Anvil.h"
#include "world/enchanting/Bow_Force.h"
#include "world/crafting/Recipe.h"
#include <cassert>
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

int main(){
    using namespace Bow_Force;
    using namespace Enchanting;
    static_assert(arrow_damage(1.f,0)==6.f&&arrow_damage(1.f,1)==9.f&&arrow_damage(1.f,2)==10.5f);
    static_assert(arrow_damage(1.f,3)==12.f&&arrow_damage(1.f,4)==13.5f&&arrow_damage(1.f,5)==15.f);
    static_assert(arrow_damage(.5f,5)==7.5f&&arrow_damage(.15f,2)==1.75f);
    static_assert(arrow_damage(.5f,-1)==3.f&&arrow_damage(.5f,6)==3.f);
    assert(std::string_view(roman(5))=="V"&&std::string_view(roman(4))=="IV");
    auto bow=Item_Stack{B::Bow,1,48};bow.enchant_mending=1;
    Item_Stack book{B::Book,1};
    assert(supports(K::Strong_Draw,bow)&&supports(K::Strong_Draw,book));
    for(const auto id:{B::Fishing_Rod,B::Iron_Helmet,B::Arrow,static_cast<B>(92)}){
        const Item_Stack cannot{id,1};
        assert(!supports(K::Strong_Draw,cannot));
    }
    auto bad=bow;bad.enchant_bow_force=6;
    assert(!Anvil::target(bad)&&!supports(K::Strong_Draw,bad));
    Inventory inv;inv.set_mode(Game_Mode::Survival);inv.add_xp(Inventory::xp_required_for_level(50));
    Item_Stack lapis{B::Lapis_Lazuli,3};
    uint32_t seed=1;
    Offer selected;
    for(;seed<8192;++seed){
        const auto choices=offers(book,4,seed);
        if(choices[2].available&&choices[2].kind==K::Strong_Draw){selected=choices[2];break;}
    }
    assert(seed<8192&&selected.level==5&&selected.xp_cost==3&&selected.lapis_cost==3);
    const auto previous=inv.total_xp();
    assert(!purchase(book,lapis,inv,4,seed,2,seed-1,selected)&&inv.total_xp()==previous&&lapis.count==3);
    assert(purchase(book,lapis,inv,4,seed,2,seed,selected));
    assert(book.type==B::Enchanted_Book&&book.enchant_bow_force==5&&inv.xp_level()==47&&lapis.is_empty());
    Item_Stack direct{B::Bow,1},refill{B::Lapis_Lazuli,3};
    uint32_t direct_seed=1;
    for(;direct_seed<128;++direct_seed)
        if(offers(direct,4,direct_seed)[0].kind==K::Strong_Draw)break;
    assert(direct_seed<128);
    const auto direct_offer=offers(direct,4,direct_seed)[0];
    assert(purchase(direct,refill,inv,4,direct_seed,0,direct_seed,direct_offer));
    assert(direct.type==B::Bow&&direct.enchant_bow_force==direct_offer.level&&refill.count==2);
    book.enchant_depth_grip=1;
    const auto merged=Anvil::offer(bow,book);
    assert(merged.cost==5&&merged.donor_count==1&&merged.result.enchant_bow_force==5);
    assert(merged.result.enchant_mending==1&&!merged.result.enchant_depth_grip&&merged.result.damage==48);
    assert(Anvil::offer(merged.result,book).result.is_empty());
    Item_Stack first{B::Bow,1};assert(apply(first,K::Strong_Draw,2));
    Item_Stack second{B::Book,1};assert(apply(second,K::Strong_Draw,2));
    assert(Anvil::offer(first,second).result.enchant_bow_force==3);
    const auto repaired=Anvil::offer(merged.result,Item_Stack{B::White_Wool,1});
    assert(repaired.result.damage==0&&repaired.result.enchant_bow_force==5&&repaired.result.enchant_mending==1);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    auto* spare=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1);
    *hand={B::Bow,1};*spare=repaired.result;
    assert(inv.selected_bow_force()==0);
    *hand=repaired.result;
    assert(inv.selected_bow_force()==5);
    *hand={B::Arrow,1};
    assert(inv.selected_bow_force()==0);
    std::cout<<"PASS Strength I-V: power per draw, one paid book, compatible merge and repair, only selected bow\n";
}
