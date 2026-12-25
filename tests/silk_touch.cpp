#include "world/enchanting/Anvil.h"
#include "world/enchanting/Silk_Mining.h"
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
using K=Enchanting::Kind;
constexpr B pick=static_cast<B>(82), shovel=static_cast<B>(89), axe=static_cast<B>(90), hoe=static_cast<B>(91);
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Known "+std::to_string(i);
    auto tool=[&](B b,Tool_Type t){auto& q=m_properties[static_cast<unsigned>(b)];q.tool_type=t;q.max_durability=100;};
    tool(pick,Tool_Type::Pickaxe);tool(shovel,Tool_Type::Shovel);tool(axe,Tool_Type::Axe);tool(hoe,Tool_Type::Hoe);
    auto& ore=m_properties[static_cast<unsigned>(B::Diamond_Ore)];
    ore.drop_id=static_cast<int>(B::Diamond);
    ore.drop_count=ore.drop_count_max=1;
    ore.drop_chance=1.f;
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

int main(int argc,char** argv){
    assert(argc==2);
    Item_Stack old{pick,1};old.damage=7;old.enchant_durability=2;old.enchant_efficiency=3;old.custom_name="Worn";
    const std::array<unsigned char,20> bytes{1,82,0,1,7,0,0,0,2,3,0,0,0,0,0,4,'W','o','r','n'};
    const std::string legacy(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    const auto old_load=World_Transaction::item_state(legacy);
    assert(old_load&&same(*old_load,old));
    Item_Stack silk=old;
    assert(Enchanting::apply(silk,K::Silk_Touch,9)&&silk.enchant_silk_touch==1);
    assert(!Enchanting::apply(silk,K::Fortune,3));
    auto wire=World_Transaction::item_bytes(silk);
    assert(wire&&(*wire)[0]==103);
    auto prior_silk=legacy;prior_silk[0]=4;
    const auto prior_bridge=World_Transaction::item_state(prior_silk);
    assert(prior_bridge&&same(*prior_bridge,silk));
    const auto decoded=World_Transaction::item_state(*wire);
    assert(decoded&&same(*decoded,silk)&&!same(*decoded,old)&&same(Item_Stack_Transfer::unnamed(silk,1),
            (Item_Stack{pick,1,7,2,3,0,0,0,0,0,{},nullptr,0,1})));
    auto invalid=prior_silk;invalid[10]=1;
    assert(!World_Transaction::item_state(invalid));
    invalid=prior_silk;invalid[0]=5;
    assert(!World_Transaction::item_state(invalid));
    auto invalid_item=silk;invalid_item.enchant_fortune=2;
    assert(!World_Transaction::item_bytes(invalid_item));
    invalid_item=silk;invalid_item.type=B::Iron_Boots;assert(!World_Transaction::item_bytes(invalid_item));

    Item_Stack book{B::Book,1},fortune_book{B::Book,1};
    assert(Enchanting::apply(book,K::Silk_Touch,1)&&book.type==B::Enchanted_Book);
    assert(Enchanting::apply(fortune_book,K::Fortune,2));
    assert(Anvil::offer(old,book).result.enchant_silk_touch==1);
    assert(Anvil::offer(silk,fortune_book).result.is_empty());
    Item_Stack fortune=old;fortune.enchant_fortune=2;
    assert(Anvil::offer(fortune,book).result.is_empty()&&!Enchanting::apply(fortune,K::Silk_Touch,1));
    assert(!Enchanting::supports(K::Silk_Touch,{hoe,1}));
    assert(Enchanting::supports(K::Fortune,{hoe,1})&&Enchanting::supports(K::Efficiency,{hoe,1}));
    assert(Silk_Mining::captures(B::Diamond_Ore,0,silk,true));
    assert(!Silk_Mining::captures(B::Diamond_Ore,0,silk,false)); // insufficient tier
    assert(!Silk_Mining::captures(B::Diamond_Ore,1,silk,true));
    auto shovel_silk=Item_Stack{shovel,1};
    auto axe_silk=Item_Stack{axe,1};
    assert(Enchanting::apply(shovel_silk,K::Silk_Touch,1)&&Enchanting::apply(axe_silk,K::Silk_Touch,1));
    assert(Silk_Mining::captures(B::Grass,0,shovel_silk,true)&&!Silk_Mining::captures(B::Grass,0,silk,true));
    assert(Silk_Mining::captures(B::Melon,0,axe_silk,true)&&!Silk_Mining::captures(B::Melon,0,silk,true));
    assert(Silk_Mining::captures(B::Oak_Leaf,0,axe_silk,true)&&Silk_Mining::captures(B::Palm_Leaves,Leaf_Decay::persistent_bit,axe_silk,true));
    assert(!Silk_Mining::captures(B::Oak_Leaf,0,silk,true)&&!Silk_Mining::captures(B::Oak_Leaf,1,axe_silk,true));
    assert(Silk_Mining::captures(B::Ice,0,silk,true)&&!Silk_Mining::captures(B::Ice,0,shovel_silk,true));
    assert(Silk_Mining::captures(Glass_Panes::glass,0,silk,true)); // glass harvesting was added in stage 592
    for(B b:{B::Grass,B::Water,B::Chest})
        assert(!Silk_Mining::captures(b,0,silk,true));
    bool offered=false;
    for(unsigned seed=0;seed<80;++seed){
        for(auto o:Enchanting::offers(old,3,seed))offered|=o.available&&o.kind==K::Silk_Touch&&o.level==1;
        for(auto o:Enchanting::offers(fortune,3,seed))assert(!o.available||o.kind!=K::Silk_Touch);
        for(auto o:Enchanting::offers(silk,3,seed))assert(!o.available||o.kind!=K::Fortune);
    }
    assert(offered);

    Inventory inv, restored, restored_binary;
    inv.set_mode(Game_Mode::Survival);restored.set_mode(Game_Mode::Survival);
    inv.deserialize("sel 0\nh 0 82 1\nhd 0 7\nhe 0 2\nench h 0 3 0 0 0 0 0\nname h 0 \"Worn\"\nsilk h 0\n"
                    "ui_return 6 82 1 7 2 3 0 0 0 0 0 \"Worn\" silk\n");
    assert(same(inv.get_selected_stack(),silk)&&same(inv.offhand(),silk));
    restored.deserialize(inv.serialize());
    assert(same(restored.get_selected_stack(),silk)&&same(restored.offhand(),silk));
    const auto bag=World_Transaction::Inventory_Codec::capture(inv);
    assert(bag&&World_Transaction::Inventory_Codec::restore(restored_binary,*bag));
    assert(same(restored_binary.get_selected_stack(),silk)&&same(restored_binary.offhand(),silk));

    std::array<Item_Stack,Coffer_Payload::slots> contents{},unpacked{};
    contents.fill(silk);
    Item_Stack coffer;
    assert(Coffer_Payload::pack(contents,coffer)&&coffer.coffer->size()==1+contents.size()*wire->size());
    assert(Coffer_Payload::unpack(coffer,unpacked)&&same(unpacked.front(),silk)&&same(unpacked.back(),silk));
    auto coffer_wire=World_Transaction::item_bytes(coffer);
    const auto coffer_roundtrip=World_Transaction::item_state(*coffer_wire);
    assert(coffer_roundtrip&&Coffer_Payload::unpack(*coffer_roundtrip,unpacked)&&same(unpacked[13],silk));

    Dropped_Item a,b;
    a.stack=silk;b.stack=old;
    std::stringstream stream;
    assert(Dropped_Item_Codec::write(stream,a)&&Dropped_Item_Codec::write(stream,b));
    Dropped_Item temp;
    assert(Dropped_Item_Codec::read(stream,temp)&&Dropped_Item_Codec::equal(a,temp));
    assert(Dropped_Item_Codec::read(stream,temp)&&Dropped_Item_Codec::equal(b,temp));
    std::stringstream carrier;
    auto cargo=Block_Entity::make(Block_Entity_Type::Chest);
    cargo.slots[0]=silk;cargo.slots[1]=old;
    Carrier_Save::write(carrier,{0,65,0},4.f,&cargo);
    cargo.slots[0]=old;
    Carrier_Save::write(carrier,{1,65,0},4.f,&cargo);
    Carrier_Save::Record record;
    assert(Carrier_Save::read(carrier,record,1250)&&same(record.cargo.slots[0],silk)&&same(record.cargo.slots[1],old));
    assert(Carrier_Save::read(carrier,record,1250)&&same(record.cargo.slots[0],old));

    const std::filesystem::path chest_path=argv[1];
    Block_Entity_Map stored, reloaded;
    cargo.slots[0]=silk;
    stored.emplace(glm::ivec3{1,2,3},cargo);
    assert(Block_Entity_Store::save(chest_path,stored)&&Block_Entity_Store::load(chest_path,reloaded));
    assert(reloaded.size()==1&&same(reloaded.begin()->second.slots[0],silk)&&same(reloaded.begin()->second.slots[1],old));

    Dropped_Item_Manager drops;
    std::function<void()> publish;
    assert(drops.prepare_player_drops({0,64,0},B::Diamond_Ore,true,0,{},publish,true));
    publish();
    assert(drops.size()==1&&drops.get_items()[0].stack.type==B::Diamond_Ore&&drops.get_items()[0].stack.count==1&&drops.get_items()[0].experience==0);
    assert(drops.prepare_player_drops({0,64,0},B::Diamond_Ore,true,0,{},publish));
    publish();
    assert(drops.size()==3&&drops.get_items()[1].stack.type==B::Diamond&&drops.get_items()[2].experience==5);
    assert(drops.prepare_player_drops({0,64,0},B::Diamond_Ore,false,0,{},publish,true));
    publish();
    assert(drops.size()==3);
    std::cout<<"PASS: Gentle Mining offers, conflicts, legacy byte decoding, movement, inventory, coffer, chest JSON, consecutive drop/carrier rows and ore/XP replacement.\n";
}
