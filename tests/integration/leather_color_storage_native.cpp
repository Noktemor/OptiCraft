#include "entities/player/Item_Stack_Transfer.h"
#include "world/storage/Inventory_Codec.h"
#include "world/storage/Coffer_Payload.h"
#include "world/storage/Silk_Text.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/decoration/Armor_Stands.h"
#include "world/enchanting/Anvil.h"
#include "mobs/Carrier_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <iterator>
using B=Block_Types;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static bool same_exact(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::array types{B::Leather_Helmet,B::Leather_Chestplate,B::Leather_Leggings,B::Leather_Boots};
    unsigned checked=0;
    for(auto t:types)for(auto color:{0u,0x01000000u,0x01010203u,0x01ffffffu,0x01a94287u}){
        Item_Stack s{t,1,3};s.leather_color=color;s.enchant_protection=1;s.anvil_work=2;s.custom_name="Colored leather";
        ck(valid_leather_color(s),"valid RGB");
        auto bytes=World_Transaction::item_bytes(s);
        ck(bytes.has_value(),"binary encode");
        auto read=World_Transaction::item_state(*bytes);ck(read&&same_exact(s,*read),"binary exact incl rank and work");
        std::stringstream text;Silk_Text::write_suffix(text,s);
        Item_Stack t0{t,1,3};t0.custom_name=s.custom_name;
        ck(Silk_Text::read_suffix(text,t0)&&same_exact(t0,s),"text exact incl rank and work");
        std::array<Item_Stack,2> slots{};ck(Item_Stack_Transfer::insert(slots,s,true)==1&&same_exact(slots[0],s),"actual bag transfer");
        auto changed=s;changed.leather_color=(color==0x01ffffffu?0x01000000u:0x01ffffffu);
        ck(!Item_Stack_Transfer::same(s,changed),"distinct pigment identities");
        ++checked;
    }
    Item_Stack helmet{B::Leather_Helmet,1,4};helmet.leather_color=0x01000000u;helmet.enchant_protection=1;helmet.anvil_work=1;helmet.custom_name=std::string(24,'x');
    auto chest=helmet;chest.type=B::Leather_Chestplate;chest.leather_color=0x01ff8e31u;
    auto leggings=helmet;leggings.type=B::Leather_Leggings;leggings.leather_color=0x01ffffffu;
    auto boots=helmet;boots.type=B::Leather_Boots;boots.leather_color=0x01203261u;
    for(auto bad:{0x02000000u,0xffffffu}){auto malformed=helmet;malformed.leather_color=bad;ck(!World_Transaction::item_bytes(malformed),"reject invalid flags");}
    auto wrong=helmet;wrong.type=B::Iron_Helmet;ck(!World_Transaction::item_bytes(wrong),"reject non-leather color");
    wrong=helmet;wrong.count=2;ck(!World_Transaction::item_bytes(wrong),"reject count two");
    auto bytes=World_Transaction::item_bytes(helmet);ck(bool(bytes),"colored encode");
    for(size_t n=0;n<bytes->size();++n)ck(!World_Transaction::item_state(std::string_view(*bytes).substr(0,n)),"truncated binary rejects");
    for(const char* suffix:{" lc 1 256 1 2"," lc 2 0 1 2"," lc 1 -1 2 3"," lc 1 1 2 3 lc 1 1 2 3"," lc 1 1 2 3 aw 1 1"}){
        Item_Stack z{B::Leather_Helmet,1};std::stringstream input(suffix);ck(!Silk_Text::read_suffix(input,z)&&z.leather_color==0,"bad suffix fails closed");
    }
    // Inventory ordinary snapshot, offhand suffix, and canonical transactional codec.
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)=helmet;inv.swap_offhand();
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)=boots;
    *inv.get_panel_slot_mutable(0)=leggings;
    auto equip=chest;ck(inv.equip_armor_from(equip)&&equip.is_empty(),"ordinary armor equip");
    auto check_owner=[&](const Inventory& loaded){
        ck(same_exact(loaded.offhand(),helmet)&&same_exact(loaded.get_hotbar_slot(0),boots)&&same_exact(loaded.get_panel_slot(0),leggings)&&same_exact(loaded.get_armor_slot(1),chest),"four slots preserve pigment");
    };
    Inventory legacy;legacy.set_mode(Game_Mode::Survival);legacy.deserialize(inv.serialize());check_owner(legacy);
    auto snapshot=World_Transaction::Inventory_Codec::capture(inv);Inventory restored;
    ck(snapshot&&World_Transaction::Inventory_Codec::restore(restored,*snapshot),"binary inventory restore");check_owner(restored);
    auto box=Block_Entity::make(Block_Entity_Type::Chest);box.slots[0]=helmet;box.slots[1]=chest;box.slots[2]=leggings;box.slots[3]=boots;
    Block_Entity_Map map,loaded;map.emplace(glm::ivec3{1,2,3},box);
    auto path=std::filesystem::path(argv[1]);ck(Block_Entity_Store::save(path,map)&&Block_Entity_Store::load(path,loaded),"actual JSON container");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],loaded.at({1,2,3}).slots[i]),"container exact");
    std::ifstream raw(path);const std::string json((std::istreambuf_iterator<char>(raw)),std::istreambuf_iterator<char>());
    const std::string field="\"leather_color_v1\":16777216";const auto at=json.find(field);
    ck(at!=std::string::npos,"persisted flag field");
    for(const char* val:{"0","1.5","33554432","\"red\""}){
        auto invalid=json;invalid.replace(at,field.size(),std::string("\"leather_color_v1\":")+val);
        std::ofstream out(path);out<<invalid;out.close();
        ck(!Block_Entity_Store::load(path,loaded)&&same_exact(helmet,loaded.at({1,2,3}).slots[0]),"invalid JSON rejected without mutation");
    }
    Inventory duplicate;duplicate.set_mode(Game_Mode::Survival);
    duplicate.deserialize("h 0 144 1\nleather_color h 0 1 1 2 3\nleather_color h 0 1 4 5 6\n");
    ck(duplicate.get_hotbar_slot(0).type==B::Leather_Helmet&&duplicate.get_hotbar_slot(0).leather_color==0,"duplicate legacy color discarded without inventing pigment");
    Item_Stack coffer;std::array<Item_Stack,27> unpacked{};ck(Coffer_Payload::pack(box.slots,coffer)&&Coffer_Payload::unpack(coffer,unpacked),"packed coffer storage");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],unpacked[i]),"coffer exact");
    Armor_Stands stands;ck(stands.place({3,7,3},0),"stand");
    for(unsigned i=0;i<4;++i)ck(stands.equip(0,i,box.slots[i]),"equip stand");
    std::stringstream armor;stands.write(armor);Armor_Stands loaded_stands;ck(bool(armor)&&loaded_stands.read(armor),"armor stand codec");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],loaded_stands.stands()[0].gear[i]),"stand exact");
    Mob_Equipment mob;for(unsigned i=0;i<4;++i){auto item=box.slots[i];ck(mob.equip_armor_from(item)&&item.is_empty(),"real equipment admission");}
    Wild_Mob_Save::Record row;row.group=Wild_Mob_Save::Group::Hostile;Wild_Mob_Save::capture_equipment(row,mob);row.position={1,65,8};row.hp=20;
    std::stringstream wild;Wild_Mob_Save::write(wild,row);Wild_Mob_Save::Record saved_wild;
    ck(Wild_Mob_Save::read(wild,saved_wild),"actual hostile record save/load");Mob_Equipment again;
    ck(Wild_Mob_Save::restore_equipment(saved_wild,again)&&again.recoverable_armor==mob.recoverable_armor,"hostile gear snapshot");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],again.slots[i+2]),"hostile exact");
    std::stringstream caravan;Carrier_Save::write(caravan,{1,20,3},10,&box);Carrier_Save::Record rec;
    ck(Carrier_Save::read(caravan,rec,1402),"carrier text codec");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],rec.cargo.slots[i]),"carrier exact");
    Dropped_Item_Manager drops;std::function<void()> commit;
    ck(drops.prepare_mob_rewards({1,20,3},std::span<const Item_Stack>(box.slots.data(),4),0,commit),"prepare loot");commit();
    std::stringstream drop;drops.save(drop);Dropped_Item_Manager reread;ck(bool(drop)&&reread.load(drop)&&reread.get_items().size()==4,"physical drop snapshot");
    for(unsigned i=0;i<4;++i)ck(same_exact(box.slots[i],reread.get_items()[i].stack),"drops exact");
    auto repaired=Anvil::offer(helmet,{B::Leather,1});ck(!repaired.result.is_empty()&&repaired.result.leather_color==helmet.leather_color&&repaired.result.damage<helmet.damage,"repair keeps color");
    std::cout<<"PASS "<<checked<<" armor/color combinations; binary/text, transfer, bag/armor/offhand, JSON, coffer, stand, hostile gear, carrier, drops, repair. Item_Stack sizeof="<<sizeof(Item_Stack)<<"\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
