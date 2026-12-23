#include "legacy_rank_fixture.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Carrier_Save.h"
#include <array>
#include <chrono>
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
    m_properties[static_cast<unsigned>(B::Fishing_Rod)].max_durability=90;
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
    assert(argc==1||argc==2);
    const auto id=std::to_string(static_cast<unsigned>(B::Fishing_Rod));
    const auto bk=std::to_string(static_cast<unsigned>(B::Enchanted_Book));
    // Every older book variant, including both levels of wrapping.
    unsigned combinations=0;
    for(int depth=0;depth<2;++depth)for(int mend=0;mend<2;++mend)
      for(int frost=0;frost<3;++frost)for(int breath=0;breath<4;++breath)
      for(int silk=0;silk<2;++silk)for(int force=0;force<=5;++force){
        Item_Stack book{B::Enchanted_Book,1};
        book.enchant_mending=mend;book.enchant_frost_step=frost;
        book.enchant_deep_breath=breath;book.enchant_silk_touch=silk;book.enchant_depth_grip=depth;
        book.enchant_bow_force=force;
        for(int call=1;call<=3;++call){
            book.enchant_water_call=call;
            const auto legacy=World_Transaction::item_state(Legacy_Rank_Fixture::bytes(book));
            assert(legacy&&same(*legacy,book));
            const auto wrapped=World_Transaction::item_bytes(book);
            assert(wrapped&&Legacy_Rank_Fixture::has_pair(*wrapped,13,call));
            const auto decoded=World_Transaction::item_state(*wrapped);
            assert(decoded&&same(*decoded,book));
            std::stringstream suffix;Silk_Text::write_suffix(suffix,book);
            Item_Stack text{B::Enchanted_Book,1};
            assert(Silk_Text::read_suffix(suffix,text)&&same(text,book));
            ++combinations;
        }
    }
    assert(combinations==1728);
    Item_Stack rod{B::Fishing_Rod,1};rod.damage=17;rod.custom_name="Still Water";rod.enchant_mending=1;rod.enchant_water_call=3;
    Item_Stack old=rod;old.enchant_water_call=0;
    Item_Stack book{B::Enchanted_Book,1};book.enchant_bow_force=5;book.enchant_depth_grip=1;book.enchant_water_call=2;
    assert(!same(rod,old)&&Item_Stack_Transfer::unnamed(rod,1).enchant_water_call==3);
    for(const auto type:{B::Bow,B::Iron_Helmet,B::Book,k_draft_book,B::Dirt}){
        auto bad=rod;bad.type=type;assert(!World_Transaction::item_bytes(bad));
    }
    auto invalid=rod;invalid.count=2;assert(!World_Transaction::item_bytes(invalid));
    invalid=rod;invalid.enchant_water_call=4;assert(!World_Transaction::item_bytes(invalid));
    invalid=rod;invalid.enchant_water_call=-1;assert(!World_Transaction::item_bytes(invalid));
    invalid=rod;invalid.enchant_bow_force=1;assert(!World_Transaction::item_bytes(invalid));
    const auto bytes=World_Transaction::item_bytes(rod);
    assert(bytes&&Legacy_Rank_Fixture::has_pair(*bytes,13,3));
    const auto legacy=Legacy_Rank_Fixture::bytes(rod);
    for(unsigned inner:{0u,2u,3u,11u,101u,102u}){
        auto bad=legacy;bad[2]=static_cast<char>(inner);assert(!World_Transaction::item_state(bad));
    }
    for(unsigned level:{0u,4u,255u}){
        auto bad=legacy;bad[1]=static_cast<char>(level);assert(!World_Transaction::item_state(bad));
    }
    auto inverted=Legacy_Rank_Fixture::bytes(book);
    assert(inverted[0]==101&&inverted[2]==100);
    std::swap(inverted[0],inverted[2]);std::swap(inverted[1],inverted[3]);
    assert(!World_Transaction::item_state(inverted));
    assert(!World_Transaction::item_state(legacy.substr(0,2)));
    assert(!World_Transaction::item_state(bytes->substr(0,2)));
    assert(!World_Transaction::item_state(*bytes+"x"));

    Inventory inventory,restored,binary;
    inventory.set_mode(Game_Mode::Survival);restored.set_mode(Game_Mode::Survival);
    inventory.deserialize("sel 0\nh 0 "+id+" 1\nhd 0 17\nname h 0 \"Still Water\"\nmend h 0 1\nwatercall h 0 3\nwatercall h 0 5\n"
                          "s 2 "+bk+" 1\nwatercall s 2 1\n"
                          "ui_return 6 "+id+" 1 0 0 0 0 0 0 0 0 \"\" watercall 2\n");
    auto verify=[&](Inventory& inv){
        assert(same(inv.get_selected_stack(),rod)&&inv.fishing_rod_water_call(false)==3&&inv.fishing_rod_water_call(true)==2);
        assert(inv.get_panel_slot(2).enchant_water_call==1);
        inv.select_index(1);assert(inv.fishing_rod_water_call(false)==0);inv.select_index(0);
    };
    verify(inventory);
    restored.deserialize(inventory.serialize());verify(restored);
    const auto backpack=World_Transaction::Inventory_Codec::capture(inventory);
    assert(backpack&&World_Transaction::Inventory_Codec::restore(binary,*backpack));verify(binary);
    assert(binary.try_add_stack(book)==1&&same(binary.get_hotbar_slot(1),book));

    for(const auto suffix:{" watercall 0"," watercall 4"," watercall 01"," watercall 11"," watercall 1 x",
                           " watercall 1 watercall 1"," depth 1watercall 2"," bowforce 2watercall 1",
                           " watercall 1 bowforce 2"," watercall \n1"}){
        std::istringstream in(suffix);Item_Stack v{B::Enchanted_Book,1};
        assert(!Silk_Text::read_suffix(in,v));
    }
    std::istringstream eol(" watercall \n1");
    Item_Stack empty{B::Fishing_Rod,1};
    assert(!Silk_Text::read_suffix(eol,empty)&&eol.peek()=='\n');
    Dropped_Item a,b,got;
    a.stack=rod;b.stack=old;
    std::stringstream drops;
    assert(Dropped_Item_Codec::write(drops,a)&&Dropped_Item_Codec::write(drops,b));
    assert(Dropped_Item_Codec::read(drops,got)&&Dropped_Item_Codec::equal(a,got));
    assert(Dropped_Item_Codec::read(drops,got)&&Dropped_Item_Codec::equal(b,got));

    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[0]=rod;chest.slots[1]=book;chest.slots[2]=old;
    std::stringstream carrier;
    Carrier_Save::write(carrier,{0,65,0},5.f,&chest);
    Carrier_Save::Record load;
    assert(Carrier_Save::read(carrier,load,1250));
    assert(same(load.cargo.slots[0],rod)&&same(load.cargo.slots[1],book)&&same(load.cargo.slots[2],old));
    const auto path=argc==2?std::filesystem::path(argv[1]):std::filesystem::temp_directory_path()/
        ("opticraft-water-call-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    Block_Entity_Map entities,roundtrip;
    entities.emplace(glm::ivec3{1,2,3},chest);
    assert(Block_Entity_Store::save(path,entities)&&Block_Entity_Store::load(path,roundtrip));
    const auto& saved=roundtrip.at({1,2,3}).slots;
    assert(same(saved[0],rod)&&same(saved[1],book)&&same(saved[2],old));
    std::ifstream in(path);
    std::string bad_json{std::istreambuf_iterator<char>(in),{}};in.close();
    constexpr std::string_view field="\"enchantments_v2\":[[10,1],[13,3]]";
    const auto prop=bad_json.find(field);assert(prop!=std::string::npos);
    bad_json.replace(prop,field.size(),"\"water_call\":3.5");
    {std::ofstream bad_file(path);bad_file<<bad_json;}
    assert(!Block_Entity_Store::load(path,roundtrip));
    if(argc==1)std::filesystem::remove(path);

    std::array<Item_Stack,Coffer_Payload::slots> unpacked{};
    Item_Stack coffer;
    assert(Coffer_Payload::pack(chest.slots,coffer));
    const auto packed=World_Transaction::item_bytes(coffer);
    assert(packed);
    const auto reopened=World_Transaction::item_state(*packed);
    assert(reopened&&Coffer_Payload::unpack(*reopened,unpacked));
    assert(same(unpacked[0],rod)&&same(unpacked[1],book)&&same(unpacked[2],old));
    std::cout<<"PASS: 1728 book combinations retaining full logical ranks across legacy and packed rows, nested-header/malformed rejection, both hands, unchanged stack identity fields, drops, chest, coffer and carrier\n";
}
