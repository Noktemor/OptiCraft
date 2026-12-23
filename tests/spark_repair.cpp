#include "world/enchanting/Anvil.h"
#include "world/enchanting/Spark_Repair.h"
#include "world/fluids/Frost_Step.h"
#include "world/crafting/Recipe.h"
#include "world/storage/Inventory_Codec.h"
#include <cassert>
#include <iostream>
#include <limits>

using B=Block_Types;
using K=Enchanting::Kind;
constexpr auto iron_pick=static_cast<B>(92); // authored Iron Pickaxe in assets/blocks.json
// Real Inventory/Anvil code; this fixture supplies only item properties.
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    const auto item=[&](B type,const char* name,int max,Armor_Slot armor=Armor_Slot::None){
        auto& p=m_properties[unsigned(type)];p.name=name;p.max_durability=max;p.armor_slot=armor;
    };
    item(iron_pick,"Iron Pickaxe",250);
    m_properties[unsigned(iron_pick)].tool_type=Tool_Type::Pickaxe;
    item(B::Banded_Shield,"Banded Shield",336);
    item(B::Iron_Helmet,"Iron Helmet",165,Armor_Slot::Head);
    item(B::Enchanted_Book,"Enchanted Book",0);
    item(B::Stone,"Stone",0);
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}

static Item_Stack gear(B type,int damage){
    Item_Stack item{type,1,damage};item.enchant_mending=1;assert(valid_mending(item));return item;
}

int main(){
    int frost1=0,frost2=0,spark=0,other=0;
    for(unsigned roll=0;roll<16;++roll){
        const int f=Frost_Step::treasure_level(roll);
        const bool m=Spark_Repair::fishing_treasure(roll);
        assert(!(f>0&&m));frost1+=f==1;frost2+=f==2;spark+=m;other+=f==0&&!m;
    }
    assert(frost1==3&&frost2==1&&spark==4&&other==8);
    for(unsigned seed=0;seed<512;++seed)for(int tier=1;tier<=4;++tier)
        for(const auto offer:Enchanting::offers({B::Book,1},tier,seed))assert(offer.kind!=K::Mending);

    Item_Stack book{B::Book,1};
    assert(Enchanting::apply(book,K::Mending,19)&&book.type==B::Enchanted_Book&&book.enchant_mending==1);
    assert(!Enchanting::apply(book,K::Mending,2));
    assert(Anvil::offer({B::Stone,1},book).result.is_empty());
    assert(Anvil::offer({iron_pick,2},book).result.is_empty());
    const auto offer=Anvil::offer({iron_pick,1,5},book);
    assert(offer.donor_count==1&&offer.cost==1&&offer.result.enchant_mending==1&&offer.result.damage==5);
    assert(Anvil::offer(offer.result,book).result.is_empty());

    Inventory player;player.set_mode(Game_Mode::Survival);
    auto* hand=player.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    *hand=gear(B::Banded_Shield,10);player.swap_offhand();
    *hand=offer.result;
    *player.get_panel_slot_mutable(0)=gear(iron_pick,13);
    auto helmet=gear(B::Iron_Helmet,11);assert(player.equip_armor_from(helmet));
    player.add_xp(100);
    assert(player.total_xp()==100&&hand->damage==5&&player.offhand().damage==10);
    player.collect_experience_orb(4);
    assert(player.total_xp()==101&&hand->damage==0&&player.offhand().damage==10);
    player.collect_experience_orb(2);
    assert(player.total_xp()==101&&player.offhand().damage==6&&player.get_armor_slot(0).damage==11);
    player.collect_experience_orb(10);
    assert(player.total_xp()==108&&player.offhand().damage==0&&player.get_armor_slot(0).damage==11);
    player.collect_experience_orb(6);
    assert(player.total_xp()==108&&player.get_armor_slot(0).damage==0);
    player.collect_experience_orb(2);
    assert(player.total_xp()==110&&player.get_panel_slot_mutable(0)->damage==13);

    Inventory restored;restored.set_mode(Game_Mode::Survival);restored.deserialize(player.serialize());
    assert(restored.get_selected_stack().enchant_mending==1&&restored.offhand().enchant_mending==1);
    assert(restored.get_armor_slot(0).enchant_mending==1&&restored.get_panel_slot_mutable(0)->enchant_mending==1);
    assert(restored.total_xp()==110);
    using Codec=World_Transaction::Inventory_Codec;
    const auto packed=Codec::capture(player); Inventory restored_binary;
    assert(packed&&Codec::restore(restored_binary,*packed));
    assert(restored_binary.get_selected_stack().enchant_mending==1&&restored_binary.offhand().enchant_mending==1);
    assert(restored_binary.get_armor_slot(0).enchant_mending==1&&restored_binary.total_xp()==110);
    restored.deserialize("h 0 "+std::to_string(unsigned(B::Stone))+" 1\nmend h 0 1\n");
    assert(restored.get_selected_stack().type==B::Stone&&restored.get_selected_stack().enchant_mending==0);
    player.set_mode(Game_Mode::Creative);
    *hand=gear(iron_pick,3);player.collect_experience_orb(3);
    assert(player.total_xp()==113&&hand->damage==3);

    int wear=1;assert(Spark_Repair::repair_one(wear,1)==0&&wear==0);
    wear=std::numeric_limits<int>::max();
    assert(Spark_Repair::repair_one(wear,std::numeric_limits<int>::max())==1073741823&&wear==0);
    std::cout<<"PASS: Repair Spark treasure/Anvil, one-portioned XP, hands/equipment, item isolation, old inventory compatibility.\n";
}
