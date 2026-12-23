#include "world/enchanting/Anvil.h"
#include "world/enchanting/Depth_Grip.h"
#include "world/crafting/Recipe.h"
#include <cassert>
#include <iostream>

using B=Block_Types;
using K=Enchanting::Kind;

// Production transactions, offers and Inventory, using a tiny registry for test items.
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    const auto item=[&](B id,const char* name,int durability=0,Armor_Slot slot=Armor_Slot::None){
        auto& p=m_properties[unsigned(id)];p.name=name;p.max_durability=durability;p.armor_slot=slot;
    };
    item(B::Iron_Helmet,"Iron Helmet",165,Armor_Slot::Head);
    item(B::Iron_Boots,"Iron Boots",195,Armor_Slot::Feet);
    item(B::Book,"Book");item(B::Enchanted_Book,"Enchanted Book");item(B::Lapis_Lazuli,"Lapis Lazuli");
    item(B::Iron_Ingot,"Iron Ingot");item(B::Stone,"Stone");
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}

int main(){
    using namespace Enchanting;
    using namespace Depth_Grip;
    static_assert(work_seconds(1.f,false)==1.f&&work_seconds(1.f,true)==.5f);
    static_assert(work_seconds(.25f,false)+work_seconds(.25f,true)+work_seconds(.25f,false)==.625f);
    static_assert(below_waterline(.874f,0,false,false)&&!below_waterline(.875f,0,false,false));
    static_assert(below_waterline(.99f,0,true,false)&&!below_waterline(1.f,0,true,false));
    static_assert(below_waterline(.20f,6,false,false)&&!below_waterline(.23f,6,false,false));
    static_assert(below_waterline(.80f,8|6,false,false)&&!below_waterline(.95f,8|6,false,false));
    static_assert(below_waterline(.80f,160,false,true)&&!below_waterline(.95f,160,false,true));
    static_assert(!below_waterline(-.01f,0,false,false));

    Item_Stack bare{B::Iron_Helmet,1,35}, boots{B::Iron_Boots,1}, book{B::Book,1};
    bare.enchant_deep_breath=3;
    bare.enchant_mending=1;
    assert(supports(K::Depth_Grip,bare)&&supports(K::Depth_Grip,book)&&!supports(K::Depth_Grip,boots));
    assert(!apply(boots,K::Depth_Grip,1)&&!apply(bare,K::Depth_Grip,0));
    Item_Stack invalid=bare;
    invalid.enchant_depth_grip=2;
    assert(!supports(K::Depth_Grip,invalid)&&!Anvil::target(invalid));
    Inventory inv;
    inv.set_mode(Game_Mode::Survival);
    inv.add_xp(Inventory::xp_required_for_level(50));
    Item_Stack lapis{B::Lapis_Lazuli,3};
    uint32_t seed=1; int index=-1; Offer desired;
    for(;seed<8192&&index<0;++seed){
        const auto rolled=offers(book,4,seed);
        assert(rolled==offers(book,4,seed));
        for(int i=0;i<3;++i)if(rolled[i].available&&rolled[i].kind==K::Depth_Grip){
            desired=rolled[i];index=i;break;
        }
        if(index>=0)break;
    }
    assert(index>=0&&desired.level==1);
    const auto before_xp=inv.total_xp();
    const auto before_seed=seed;
    assert(!purchase(book,lapis,inv,4,seed,index,seed+1,desired));
    assert(book.type==B::Book&&lapis.count==3&&seed==before_seed&&before_xp==inv.total_xp());
    const auto purchased=purchase(book,lapis,inv,4,seed,index,seed,desired);
    assert(purchased&&book.type==B::Enchanted_Book&&book.enchant_depth_grip==1);
    assert(seed!=before_seed&&lapis.count==3-desired.lapis_cost&&inv.xp_level()==50-desired.xp_cost);
    const auto merge=Anvil::offer(bare,book);
    assert(merge.cost==1&&merge.donor_count==1&&merge.result.enchant_depth_grip==1);
    assert(merge.result.enchant_deep_breath==3&&merge.result.enchant_mending==1&&merge.result.damage==35);
    assert(Anvil::offer(boots,book).result.is_empty()&&Anvil::offer(merge.result,book).result.is_empty());
    assert(!apply(book,K::Depth_Grip,2));
    const auto fixed=Anvil::offer(merge.result,Item_Stack{B::Iron_Ingot,1});
    assert(fixed.result.damage==0&&fixed.result.enchant_depth_grip==1);
    auto equipped=merge.result;
    assert(inv.equipped_depth_grip()==0&&inv.equip_armor_from(equipped));
    assert(inv.equipped_depth_grip()==1&&inv.equipped_deep_breath()==3&&equipped.is_empty());

    std::cout<<"PASS depth grip: accurate sea line, no retroactive work, purchase, combined repair, equipped helmet only\n";
}
