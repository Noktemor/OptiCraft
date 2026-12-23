#include "legacy_rank_fixture.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Carrier_Save.h"
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using B=Block_Types;
constexpr B helmet=B::Iron_Helmet;
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Known "+std::to_string(i);
    m_properties[static_cast<unsigned>(B::Bow)].max_durability=240;
    auto& h=m_properties[static_cast<unsigned>(helmet)];
    h.armor_slot=Armor_Slot::Head;h.max_durability=100;
    auto& boots=m_properties[static_cast<unsigned>(B::Iron_Boots)];
    boots.armor_slot=Armor_Slot::Feet;boots.max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
Block_ID Block_Registry::get_block_id(const std::string& name)const{
    for(size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
static bool same(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}

int main(int argc,char** argv) {
    assert(argc==2);
    // Both old depth states × mending/frost/breath/silk × all five levels.
    for(int depth=0;depth<2;++depth)for(int mend=0;mend<2;++mend)
      for(int frost=0;frost<3;++frost)for(int breath=0;breath<4;++breath)for(int silk=0;silk<2;++silk){
        Item_Stack book{B::Enchanted_Book,1};
        book.enchant_mending=mend;book.enchant_frost_step=frost;
        book.enchant_deep_breath=breath;book.enchant_silk_touch=silk;book.enchant_depth_grip=depth;
        for(int force=1;force<=5;++force){
            book.enchant_bow_force=force;
            const auto old=World_Transaction::item_state(Legacy_Rank_Fixture::bytes(book));
            assert(old&&same(*old,book));
            const auto new_bytes=World_Transaction::item_bytes(book);
            assert(new_bytes&&Legacy_Rank_Fixture::has_pair(*new_bytes,12,force));
            const auto decoded=World_Transaction::item_state(*new_bytes);
            assert(decoded&&same(*decoded,book));
            std::stringstream text;
            Silk_Text::write_suffix(text,book);
            Item_Stack reloaded{B::Enchanted_Book,1};
            assert(Silk_Text::read_suffix(text,reloaded)&&same(reloaded,book));
        }
    }
    Item_Stack original{B::Bow,1};
    original.damage=7;original.enchant_durability=2;original.enchant_mending=1;
    original.custom_name="Nightwind";
    auto bow=original;bow.enchant_bow_force=5;
    Item_Stack donor{B::Enchanted_Book,1};donor.enchant_bow_force=3;
    donor.enchant_depth_grip=1;donor.enchant_deep_breath=2;donor.enchant_mending=1;
    const auto new_bytes=World_Transaction::item_bytes(bow);
    assert(new_bytes&&Legacy_Rank_Fixture::has_pair(*new_bytes,12,5));
    const auto legacy=Legacy_Rank_Fixture::bytes(bow);
    assert(!same(bow,original)&&Item_Stack_Transfer::unnamed(bow,1).enchant_bow_force==5);
    Item_Stack invalid=bow;
    for(const auto type:{B::Iron_Helmet,B::Iron_Boots,B::Dirt,k_draft_book,B::Book}){
        invalid=bow;invalid.type=type;assert(!World_Transaction::item_bytes(invalid));
    }
    invalid=bow;invalid.count=2;assert(!World_Transaction::item_bytes(invalid));
    invalid=bow;invalid.enchant_bow_force=6;assert(!World_Transaction::item_bytes(invalid));
    for(unsigned tag:{0u,2u,3u,11u,100u,101u}){
        auto bad=legacy;bad[2]=static_cast<char>(tag);assert(!World_Transaction::item_state(bad));
    }
    for(unsigned force:{0u,6u,255u}){
        auto bad=legacy;bad[1]=static_cast<char>(force);assert(!World_Transaction::item_state(bad));
    }
    auto bad=legacy;bad[0]=102;assert(!World_Transaction::item_state(bad));
    assert(!World_Transaction::item_state(legacy.substr(0,2)));
    assert(!World_Transaction::item_state(new_bytes->substr(0,2)));
    assert(!World_Transaction::item_state(*new_bytes+"x"));

    const auto id=std::to_string(static_cast<unsigned>(B::Bow));
    const auto bk=std::to_string(static_cast<unsigned>(B::Enchanted_Book));
    Inventory inventory,restored,binary;
    inventory.set_mode(Game_Mode::Survival);restored.set_mode(Game_Mode::Survival);
    inventory.deserialize("sel 0\nh 0 "+id+" 1\nhd 0 7\nhe 0 2\nname h 0 \"Nightwind\"\nmend h 0 1\nbowforce h 0 5\nbowforce h 0 6\n"
                          "s 2 "+bk+" 1\nbowforce s 2 1\n"
                          "ui_return 6 "+bk+" 1 0 0 0 0 0 0 0 0 \"\" breath 2 mend 1 depth 1 bowforce 3\n");
    auto verify=[&](Inventory& inv){
        assert(same(inv.get_selected_stack(),bow)&&same(inv.offhand(),donor)&&inv.selected_bow_force()==5);
        assert(inv.get_panel_slot(2).enchant_bow_force==1);
        inv.select_index(1);assert(inv.selected_bow_force()==0);inv.select_index(0);
    };
    verify(inventory);
    restored.deserialize(inventory.serialize());verify(restored);
    auto backpack=World_Transaction::Inventory_Codec::capture(inventory);
    assert(backpack&&World_Transaction::Inventory_Codec::restore(binary,*backpack));verify(binary);
    assert(binary.try_add_stack(donor)==1&&same(binary.get_hotbar_slot(1),donor));

    for(const auto malformed:{" bowforce 6"," bowforce 05"," bowforce 11"," bowforce 1 x",
                              " bowforce 1 bowforce 1"," breath 2bowforce 1"," depth 1bowforce 5",
                              " bowforce 1 breath 2"," bowforce"," bowforce \n5"}){
        std::istringstream in(malformed);
        Item_Stack v{B::Enchanted_Book,1};
        assert(!Silk_Text::read_suffix(in,v));
    }
    std::istringstream early_eol(" bowforce \n5");
    Item_Stack empty{B::Bow,1};
    assert(!Silk_Text::read_suffix(early_eol,empty)&&early_eol.peek()=='\n');

    Dropped_Item a,b,result;
    a.stack=bow;b.stack=original;
    std::stringstream stream;
    assert(Dropped_Item_Codec::write(stream,a)&&Dropped_Item_Codec::write(stream,b));
    assert(Dropped_Item_Codec::read(stream,result)&&Dropped_Item_Codec::equal(a,result));
    assert(Dropped_Item_Codec::read(stream,result)&&Dropped_Item_Codec::equal(b,result));
    assert(!Dropped_Item_Codec::equal(a,b));
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[0]=bow;chest.slots[1]=donor;chest.slots[2]=original;
    std::stringstream caravan;
    Carrier_Save::write(caravan,{0,65,0},5.f,&chest);
    Carrier_Save::Record load;
    assert(Carrier_Save::read(caravan,load,1250));
    assert(same(load.cargo.slots[0],bow)&&same(load.cargo.slots[1],donor)&&same(load.cargo.slots[2],original));

    const std::filesystem::path path=argv[1];
    Block_Entity_Map entities,roundtrip;
    entities.emplace(glm::ivec3{1,2,3},chest);
    assert(Block_Entity_Store::save(path,entities)&&Block_Entity_Store::load(path,roundtrip));
    const auto& saved=roundtrip.at({1,2,3}).slots;
    assert(same(saved[0],bow)&&same(saved[1],donor)&&same(saved[2],original));
    std::ifstream chest_read(path);
    std::string bad_chest{std::istreambuf_iterator<char>(chest_read),{}};
    constexpr std::string_view field="\"enchantments_v2\":[[0,2],[10,1],[12,5]]";
    const auto prop=bad_chest.find(field);assert(prop!=std::string::npos);
    bad_chest.replace(prop,field.size(),"\"bow_force\":5.5");
    {std::ofstream bad_file(path);bad_file<<bad_chest;}
    assert(!Block_Entity_Store::load(path,roundtrip));

    std::array<Item_Stack,Coffer_Payload::slots> restored_coffer{};
    Item_Stack coffer;
    assert(Coffer_Payload::pack(chest.slots,coffer));
    auto coffer_bytes=World_Transaction::item_bytes(coffer);
    const auto coffer_reopen=World_Transaction::item_state(*coffer_bytes);
    assert(coffer_reopen&&Coffer_Payload::unpack(*coffer_reopen,restored_coffer));
    assert(same(restored_coffer[0],bow)&&same(restored_coffer[1],donor)&&same(restored_coffer[2],original));
    std::cout<<"PASS: all 480 Strong Draw/legacy enchantment book combinations, legacy reads and packed rows, guarded extension tags, legacy inventory, transfer, coffer, chest JSON, drops and carrier\n";
}
