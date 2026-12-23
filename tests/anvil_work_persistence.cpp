#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Enchanting.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "mobs/Carrier_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

using B=Block_Types;
using K=Enchanting::Kind;
constexpr B sword=B(95);
#ifdef OPTICRAFT_CODEC_TEST_FUTURE
static_assert(Enchanting::kind_count>Enchanting::legacy_rank_count);
#endif
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
    auto& p=m_properties[unsigned(sword)];p.max_durability=250;p.tool_type=Tool_Type::Sword;
    auto& h=m_properties[unsigned(B::Iron_Helmet)];h.max_durability=165;h.armor_slot=Armor_Slot::Head;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=64;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry registry;return registry;}
const Block_Properties& Block_Registry::get_properties(B type) const{return get_properties(static_cast<Block_ID>(type));}
const Block_Properties& Block_Registry::get_properties(Block_ID id) const{return m_properties.at(id<m_properties.size()?id:0);}
Block_ID Block_Registry::get_block_id(const std::string& name) const {
    for(unsigned i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
static std::string read(const std::filesystem::path& p){
    std::ifstream in(p,std::ios::binary);assert(in);return {std::istreambuf_iterator<char>(in),{}};
}
int main(){
    using World_Transaction::item_bytes;
    using World_Transaction::item_state;
    const auto same=[](const Item_Stack& a,const Item_Stack& b){
        return a.count==b.count&&Item_Stack_Transfer::same(a,b);
    };
    Item_Stack blade{sword,1,17};blade.custom_name="Quiet Edge";blade.enchant_sweep=2;blade.anvil_work=4;
    Item_Stack plain=blade;plain.anvil_work=0;
    Item_Stack book{B::Enchanted_Book,1};book.enchant_sweep=3;book.anvil_work=6;
    Item_Stack helmet{B::Iron_Helmet,1};helmet.anvil_work=2;
    const auto wire=item_bytes(blade),previous=item_bytes(plain);
    assert(wire&&previous&&wire->substr(3)==*previous&&wire->substr(0,3)==std::string({char(104),char(1),char(4)}));
    assert(item_state(*previous)->anvil_work==0&&same(*item_state(*wire),blade));
    assert(!same(blade,plain)&&same(Item_Stack_Transfer::unnamed(helmet,1),helmet));
    for(const auto [offset,value]:{std::pair{1,0},std::pair{1,2},std::pair{2,0},std::pair{2,7},
                                   std::pair{2,255},std::pair{3,0},std::pair{3,104}}){
        auto corrupt=*wire;corrupt[offset]=char(value);assert(!item_state(corrupt));
    }
    for(std::size_t i=0;i<wire->size();++i)assert(!item_state(wire->substr(0,i)));
    for(const auto type:{B::Air,B::Dirt,k_draft_book,k_filled_survey_map,B::Rift_Coffer}){
        auto bad=blade;bad.type=type;assert(!item_bytes(bad));
    }
    auto bad=blade;bad.count=2;assert(!item_bytes(bad));
    bad=blade;bad.anvil_work=7;assert(!item_bytes(bad));
    auto tag=Item_Stack{B::Mob_Name_Tag,1};tag.anvil_work=1;
    assert(item_state(*item_bytes(tag))->anvil_work==1);

    for(const auto* suffix:{" aw 1 0"," aw 1 7"," aw 2 1"," aw 1 -1"," aw 1 1junk"," aw 1 1 aw 1 2"," aw 1\n2"}){
        Item_Stack unchanged=plain;std::istringstream in(suffix);
        assert(!Silk_Text::read_suffix(in,unchanged)&&same(unchanged,plain));
    }
    std::istringstream old_suffix(" sweep 2");Item_Stack old_text{sword,1,17};
    assert(Silk_Text::read_suffix(old_suffix,old_text)&&old_text.enchant_sweep==2&&old_text.anvil_work==0);
    std::istringstream combined(" e2 1 14 2 aw 1 4");Item_Stack new_text{sword,1,17};
    assert(Silk_Text::read_suffix(combined,new_text)&&new_text.enchant_sweep==2&&new_text.anvil_work==4);

    Inventory inv,again,from_binary;
    inv.set_mode(Game_Mode::Survival);
    const auto sid=std::to_string(unsigned(sword)),hid=std::to_string(unsigned(helmet.type)),bid=std::to_string(unsigned(book.type));
    inv.deserialize("sel 0\nh 0 "+sid+" 1\nhd 0 17\nname h 0 \"Quiet Edge\"\nench2 h 0 1 14 2\nanvil_work h 0 1 4\n"
                    "a 0 "+hid+"\nanvil_work a 0 1 2\n"
                    "s 2 "+sid+" 1\nanvil_work s 2 1 2\nanvil_work s 2 1 3\n"
                    "ui_return 6 "+bid+" 1 0 0 0 0 0 0 0 0 \"\" e2 1 14 3 aw 1 6\n");
    assert(same(inv.get_selected_stack(),blade)&&same(inv.offhand(),book)&&inv.get_panel_slot(2).anvil_work==0);
    const auto inventory=inv.serialize();
    assert(inventory.find("anvil_work h 0 1 4\n")!=std::string::npos&&
           inventory.find("anvil_work a 0 1 2\n")!=std::string::npos);
    again.set_mode(Game_Mode::Survival);again.deserialize(inventory);
    assert(same(again.get_selected_stack(),blade)&&same(again.offhand(),book));
    auto snapshot=World_Transaction::Inventory_Codec::capture(inv);assert(snapshot);
    assert(World_Transaction::Inventory_Codec::restore(from_binary,*snapshot));
    assert(same(from_binary.get_selected_stack(),blade)&&same(from_binary.offhand(),book));
    assert(from_binary.serialize()==inventory);

    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[0]=blade;chest.slots[1]=book;chest.slots[2]=helmet;
    Item_Stack coffer;assert(Coffer_Payload::pack(chest.slots,coffer));
    std::array<Item_Stack,Coffer_Payload::slots> unpacked{};
    assert(Coffer_Payload::unpack(*item_state(*item_bytes(coffer)),unpacked)&&same(unpacked[2],helmet));
    std::stringstream g;Carrier_Save::write(g,{2,65,-1},10.f,&chest);
    Carrier_Save::Record cargo;
    assert(Carrier_Save::read(g,cargo,1300)&&same(cargo.cargo.slots[0],blade)&&same(cargo.cargo.slots[2],helmet));
    std::stringstream d;Dropped_Item a,b,out;
    a.stack=blade;b.stack=plain;
    assert(Dropped_Item_Codec::write(d,a)&&Dropped_Item_Codec::write(d,b));
    assert(Dropped_Item_Codec::read(d,out)&&Dropped_Item_Codec::equal(a,out));
    assert(Dropped_Item_Codec::read(d,out)&&Dropped_Item_Codec::equal(b,out)&&!Dropped_Item_Codec::equal(a,b));
    Mob_Equipment gear,reopened;
    const auto head=static_cast<size_t>(Mob_Equipment_Slot::Helmet);
    gear.slots[head]=helmet;Wild_Mob_Save::Record wild;wild.group=Wild_Mob_Save::Group::Hostile;
    Wild_Mob_Save::capture_equipment(wild,gear);
    assert(!wild.equipment_extra.empty());
    wild.position={1,65,8};wild.hp=20;
    std::stringstream wild_text;Wild_Mob_Save::write(wild_text,wild);
    Wild_Mob_Save::Record restored_wild;
    assert(Wild_Mob_Save::read(wild_text,restored_wild));
    assert(Wild_Mob_Save::restore_equipment(restored_wild,reopened)&&same(reopened.slots[head],helmet));

    const auto p=std::filesystem::temp_directory_path()/("anvil-work-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    Block_Entity_Map map,reloaded;map.emplace(glm::ivec3{1,2,3},chest);
    assert(Block_Entity_Store::save(p,map)&&Block_Entity_Store::load(p,reloaded));
    assert(same(reloaded.at({1,2,3}).slots[0],blade)&&same(reloaded.at({1,2,3}).slots[2],helmet));
    const auto json=read(p);const std::string field="\"anvil_work_v1\":4";
    const auto found=json.find(field);assert(found!=std::string::npos);
    for(const auto* val:{"0","7","4.5","\"4\"","null"}){
        auto corrupt=json;corrupt.replace(found,field.size(),std::string("\"anvil_work_v1\":")+val);
        {std::ofstream out(p);out<<corrupt;}
        assert(!Block_Entity_Store::load(p,reloaded)&&same(reloaded.at({1,2,3}).slots[0],blade));
    }
    std::filesystem::remove(p);
    std::cout<<"PASS anvil work: legacy zero, wrapper + e2, hotbar/armor/offhand, drops, chest/coffer/carrier/mob, invalid row rejection\n";
}
