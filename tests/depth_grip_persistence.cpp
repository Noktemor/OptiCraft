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
    // All 48 byte tags; Enchanted Books can carry every older flag together.
    for(int mend=0;mend<2;++mend)for(int frost=0;frost<3;++frost)
      for(int breath=0;breath<4;++breath)for(int silk=0;silk<2;++silk){
        Item_Stack book{B::Enchanted_Book,1};
        book.enchant_mending=mend;book.enchant_frost_step=frost;
        book.enchant_deep_breath=breath;book.enchant_silk_touch=silk;
        auto prior=World_Transaction::item_bytes(Item_Stack{B::Enchanted_Book,1});
        assert(prior);
        const int old_tag=mend?28+frost*8+breath*2+silk:
            frost?12+(frost-1)*8+breath*2+silk:
            breath?(silk?7:4)+breath:silk?4:1;
        (*prior)[0]=char(old_tag);
        const auto old=World_Transaction::item_state(*prior);
        assert(old&&same(*old,book));
        book.enchant_depth_grip=1;
        const auto updated=World_Transaction::item_bytes(book);
        assert(updated&&(*updated)[0]==103);
        (*prior)[0]=char(52+mend*24+frost*8+breath*2+silk);
        const auto legacy_depth=World_Transaction::item_state(*prior);
        assert(legacy_depth&&same(*legacy_depth,book));
        const auto decoded=World_Transaction::item_state(*updated);
        assert(decoded&&same(*decoded,book)&&!same(*old,book));
        std::stringstream textual;
        Item_Stack from_text{B::Enchanted_Book,1};
        Silk_Text::write_suffix(textual,book);
        assert(Silk_Text::read_suffix(textual,from_text)&&same(from_text,book));
    }

    Item_Stack hat{helmet,1};
    hat.enchant_deep_breath=3;hat.enchant_mending=1;hat.enchant_depth_grip=1;
    hat.enchant_durability=1;hat.damage=7;hat.custom_name="Abyss";
    Item_Stack book{B::Enchanted_Book,1};
    book.enchant_depth_grip=1;book.enchant_mending=1;book.enchant_frost_step=2;
    book.enchant_deep_breath=3;book.enchant_silk_touch=1;

    Item_Stack bad=hat;
    for(const auto type:{B::Iron_Boots,B::Dirt,k_draft_book}){
        bad=hat;bad.type=type;
        assert(!World_Transaction::item_bytes(bad));
    }
    bad=hat;bad.enchant_depth_grip=2;assert(!World_Transaction::item_bytes(bad));
    bad=hat;bad.count=2;assert(!World_Transaction::item_bytes(bad));
    bad=hat;bad.enchant_frost_step=2;assert(!World_Transaction::item_bytes(bad));
    auto bad_wire=*World_Transaction::item_bytes(hat);
    bad_wire[0]=104;assert(!World_Transaction::item_state(bad_wire));
    assert(Item_Stack_Transfer::unnamed(hat,1).enchant_depth_grip==1);

    const std::string id=std::to_string(static_cast<unsigned>(helmet));
    const std::string bk=std::to_string(static_cast<unsigned>(B::Enchanted_Book));
    Inventory inv,restored,recovered;
    inv.set_mode(Game_Mode::Survival);restored.set_mode(Game_Mode::Survival);
    inv.deserialize("sel 0\nh 0 "+id+" 1\nhd 0 7\nhe 0 1\nname h 0 \"Abyss\"\nbreath h 0 3\nmend h 0 1\ndepth h 0 1\ndepth h 0 2\n"
                    "a 0 "+id+"\ndepth a 0 1\n"
                    "ui_return 6 "+bk+" 1 0 0 0 0 0 0 0 0 \"\" silk breath 3 frost 2 mend 1 depth 1\n");
    auto verify=[&](const Inventory& v){
        assert(same(v.get_selected_stack(),hat)&&same(v.offhand(),book)&&v.equipped_depth_grip()==1);
    };
    verify(inv);
    restored.deserialize(inv.serialize());verify(restored);
    const auto wire=World_Transaction::Inventory_Codec::capture(inv);
    assert(wire&&World_Transaction::Inventory_Codec::restore(recovered,*wire));verify(recovered);
    assert(recovered.try_add_stack(book)==1);
    assert(same(recovered.get_hotbar_slot(1),book));

    const Item_Stack old{helmet,1};
    Dropped_Item drop,legacy,decoded;
    drop.stack=hat;legacy.stack=old;
    std::stringstream drops;
    assert(Dropped_Item_Codec::write(drops,drop)&&Dropped_Item_Codec::write(drops,legacy));
    assert(Dropped_Item_Codec::read(drops,decoded)&&Dropped_Item_Codec::equal(drop,decoded));
    assert(Dropped_Item_Codec::read(drops,decoded)&&Dropped_Item_Codec::equal(legacy,decoded));
    for(const auto suffix:{" depth 2"," depth 01"," depth 10"," depth 1 extra"," depth 1 depth 1"," breath 1depth 1"," mend 1depth 1"}){
        std::istringstream malformed(std::string(suffix)+"\n2 4");
        Item_Stack stack{helmet,1};
        assert(!Silk_Text::read_suffix(malformed,stack));
    }
    std::istringstream no_level(" depth \n1 2");
    Item_Stack none{helmet,1};
    assert(!Silk_Text::read_suffix(no_level,none)&&no_level.peek()=='\n');

    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[0]=hat;chest.slots[1]=book;chest.slots[2]=old;
    std::stringstream caravan;
    Carrier_Save::write(caravan,{0,65,0},5.f,&chest);
    Carrier_Save::Record carried;
    assert(Carrier_Save::read(caravan,carried,1250));
    assert(same(carried.cargo.slots[0],hat)&&same(carried.cargo.slots[1],book)&&same(carried.cargo.slots[2],old));

    const std::filesystem::path path=argv[1];
    Block_Entity_Map entities,roundtrip;
    entities.emplace(glm::ivec3{1,2,3},chest);
    assert(Block_Entity_Store::save(path,entities)&&Block_Entity_Store::load(path,roundtrip));
    const auto& saved=roundtrip.at({1,2,3}).slots;
    assert(same(saved[0],hat)&&same(saved[1],book)&&same(saved[2],old));

    std::array<Item_Stack,Coffer_Payload::slots> restored_coffer;
    Item_Stack coffer;
    assert(Coffer_Payload::pack(chest.slots,coffer));
    auto coffer_bytes=World_Transaction::item_bytes(coffer);
    auto coffer_reopen=World_Transaction::item_state(*coffer_bytes);
    assert(coffer_reopen&&Coffer_Payload::unpack(*coffer_reopen,restored_coffer));
    assert(same(restored_coffer[0],hat)&&same(restored_coffer[1],book)&&same(restored_coffer[2],old));
    std::cout<<"PASS: Depth Grip I across all 48 combinations, old positional rows still readable, exact transfer, inventory, coffer, chest JSON, consecutive drop and carrier rows\n";
}
