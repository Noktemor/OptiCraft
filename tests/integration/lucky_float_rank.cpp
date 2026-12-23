// Stage 114: real Lucky Float catalog and standard persistence owners.
// From the OptiCraft source root with an existing Release Ninja build:
//   python3 tools/link_mesh_fixture.py BUILD /tmp/lucky_float_rank tests/integration/lucky_float_rank.cpp
//   (cd BUILD && /tmp/lucky_float_rank /tmp/NEW_lucky_float_storage)
// This headless fixture reads the production assets; use a fresh storage path.
#include "world/enchanting/Anvil.h"
#include "world/fishing/Fishing_Line.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Container_Session.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Carrier_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
using B=Block_Types;
constexpr auto pick=B(92);
constexpr auto rod=B::Fishing_Rod;
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

using K=Enchanting::Kind;
constexpr K future=K::Lucky_Float;
constexpr auto book=B::Enchanted_Book;
using namespace std::string_view_literals;
namespace fs=std::filesystem;
void ck(bool p,const char* why){if(!p)throw std::runtime_error(why);}
bool equiv(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
void check_rod(const Item_Stack& actual,const Item_Stack& expected){
    ck(equiv(actual,expected)&&Enchanting::level(actual,future)==1&&
       actual.type==rod&&actual.damage==7&&actual.custom_name=="Тестовая гравировка"&&
       actual.enchant_water_call==2,"Lucky Float ID/rank + existing rod metadata unchanged");
}
int main(int argc,char** argv)try{
    ck(argc==2,"one new output directory required");
    const fs::path out(argv[1]);ck(fs::create_directories(out),"must not overlap any existing world");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"load authentic manifests without uploading to GPU");
    ck(get_block_props(rod).max_durability==64&&get_block_props(pick).tool_type==Tool_Type::Pickaxe,"use real block registry durability and tool family");
    ck(Enchanting::kind_count==28&&Enchanting::maximum(future)==3&&
       std::string_view(Enchanting::name(future))=="Lucky Float"&&
       Enchanting::definition(future)->legacy==nullptr&&static_cast<unsigned>(future)==15,"registered stock Lucky Float descriptor");
    Item_Stack original{rod,1,7};
    original.custom_name="Тестовая гравировка";original.enchant_water_call=2;
    ck(Enchanting::supports(future,original)&&!Enchanting::supports(future,{pick,1})&&
       !Enchanting::supports(future,{rod,2}),"descriptor family applies to Fishing Rod only (or Books)");
    Item_Stack tested=original;
    ck(Enchanting::apply(tested,future,1)&&!Enchanting::apply(tested,future,1),"normal apply rank + same-rank idempotence");
    ck(!equiv(original,tested)&&equiv(tested,tested),"generic comparison distinguishes rank");
    check_rod(tested,tested);
    const auto ranks=Enchanting::rank_rows(tested);
    ck(ranks&&ranks->count==2&&ranks->rows[0].id==13&&ranks->rows[0].rank==2&&
       ranks->rows[1].id==15&&ranks->rows[1].rank==1,"stable canonical ID/rank sequence including future slot 0");
    Item_Stack copy{rod,1,7};copy.custom_name=original.custom_name;
    Enchanting::copy_rank_data(copy,tested);check_rod(copy,tested);
    Enchanting::copy_rank_data(copy,Item_Stack{});
    ck(!Enchanting::has_rank_data(copy)&&copy.custom_name==original.custom_name&&copy.damage==7,
       "generic clear affects only enchantment data");
    ck(Enchanting::restore_rank_rows(copy,std::span(ranks->rows.data(),ranks->count)),"normally restore both old and future rank");
    check_rod(copy,tested);
    for(const auto reject:{std::array<Enchanting::Rank_Row,2>{{{15,1},{15,1}}},
                           std::array<Enchanting::Rank_Row,2>{{{15,1},{13,2}}},
                           std::array<Enchanting::Rank_Row,2>{{{13,2},{16,1}}},
                           std::array<Enchanting::Rank_Row,2>{{{13,2},{15,4}}},
                           std::array<Enchanting::Rank_Row,2>{{{13,2},{15,0}}}}){
        auto unchanged=copy;Enchanting::copy_rank_data(unchanged,Item_Stack{});
        const auto pristine=unchanged;
        ck(!Enchanting::restore_rank_rows(unchanged,reject)&&equiv(unchanged,pristine),
           "reject duplicate/out-of-order/unknown/over-limit/zero ID rows atomically");
    }
    auto bad_future=tested;bad_future.future_enchants[Enchanting::kind_count-Enchanting::legacy_rank_count]=1;
    ck(!Enchanting::valid_registered_ranks(bad_future)&&!World_Transaction::item_bytes(bad_future),"no silent loss of unregistered future slot");
    Item_Stack enchanted{B::Book,1};
    ck(Enchanting::apply(enchanted,future,1)&&enchanted.type==book,"generic book application / conversion");
    auto merged=Anvil::offer(tested,enchanted,std::nullopt);
    ck(merged.cost==2&&merged.result.anvil_work==1&&Enchanting::level(merged.result,future)==2&&merged.result.enchant_water_call==2,
       "equal-rank anvil transfer raises rank while preserving old ranks");
    auto higher=Anvil::offer(merged.result,merged.result,std::nullopt);
    ck(higher.cost==10&&higher.result.anvil_work==2&&Enchanting::level(higher.result,future)==3&&higher.result.enchant_water_call==3,
       "rank III from two rank II rods (and legacy Water Call reaches its cap)");
    for(const auto* upgraded:{&merged.result,&higher.result}){
        const auto encoded=World_Transaction::item_bytes(*upgraded);
        const auto decoded=encoded?World_Transaction::item_state(*encoded):std::nullopt;
        ck(decoded&&equiv(*decoded,*upgraded),"rank II/III rod item byte snapshots retain both enchantments");
    }
    auto invalid=Anvil::offer({pick,1},enchanted,std::nullopt);
    ck(invalid.result.is_empty(),"anvil denies family mismatch");
    bool seen=false;
    for(uint32_t seed=0;seed<256&&!seen;++seed){
        auto plain=original;
        const auto o=Enchanting::offers(plain,4,seed);
        for(int i=0;i<int(o.size());++i){
            if(!o[i].available||o[i].kind!=future)continue;
            auto nonce=seed;Inventory bag;bag.set_mode(Game_Mode::Survival);bag.add_xp(3000);
            Item_Stack lapis{B::Lapis_Lazuli,10};const auto xp=bag.xp_level();
            const auto completion=Enchanting::purchase(plain,lapis,bag,4,nonce,i,seed,o[i]);
            ck(completion&&completion->kind==future&&Enchanting::level(plain,future)==o[i].level&&lapis.count==10-o[i].lapis_cost&&bag.xp_level()==xp-o[i].xp_cost&&nonce==seed*1664525u+1013904223u,
               "normal table purchase includes Lucky Float descriptor and charges standard payment");
            seen=true;break;
        }
    }
    ck(seen,"registered descriptor participates in standard offers");
    std::cout<<"PASS Lucky Float: family/rank/compare/book, deterministic table purchase and anvil upgrade"<<std::endl;

    const auto bytes=World_Transaction::item_bytes(tested);
    ck(bytes.has_value(),"binary generic writer accepts registered future rank");
    const auto binary=World_Transaction::item_state(*bytes);ck(binary.has_value(),"binary item decoder");
    check_rod(*binary,tested);
    auto malformed=*bytes;
    malformed.push_back('x');
    ck(!World_Transaction::item_state(malformed),"new item decoder rejects trailing extra data");
    ck(bytes->size()>6&&uint8_t((*bytes)[0])==103&&uint8_t((*bytes)[1])==2&&
       uint8_t((*bytes)[4])==15&&uint8_t((*bytes)[5])==1,"new binary ranks encoded as canonical ID/rank bytes");
    for(const auto [index,value]:{std::pair{1,0},std::pair{4,13},std::pair{4,16},std::pair{5,0},std::pair{5,4}}){
        auto mutated=*bytes;mutated[index]=char(value);
        ck(!World_Transaction::item_state(mutated),"binary rejects unknown, repeated or invalid rank");
    }

    std::ostringstream text;Silk_Text::write_suffix(text,tested);
    std::istringstream restore_text(text.str());Item_Stack text_copy{rod,1,7};text_copy.custom_name=original.custom_name;
    ck(Silk_Text::read_suffix(restore_text,text_copy),"owner line suffix reader");
    check_rod(text_copy,tested);
    for(std::string_view malformed_suffix:{" e2 2 13 2 16 1"," e2 2 13 2 13 1"," e2 2 13 2 15 0"," e2 2 13 2 15 4"}){
        std::istringstream invalid{std::string(malformed_suffix)};
        Item_Stack unchanged{rod,1,7};unchanged.custom_name=original.custom_name;
        const auto pristine=unchanged;
        ck(!Silk_Text::read_suffix(invalid,unchanged)&&equiv(unchanged,pristine),
           "text refuses malformed ID/rank atomically");
    }

    Item_Stack signed_book{k_signed_book,1},map{k_filled_survey_map,1};
    const auto payload=Player_Book::encode({"Архив",{"", "Заметки"}});ck(payload.has_value(),"book fixture");
    signed_book.book=std::make_shared<const std::string>(*payload);map.survey_id=417;
    std::array<Item_Stack,Coffer_Payload::slots> slots{};
    slots[1]=tested;slots[4]=signed_book;slots[9]=map;slots[17]=enchanted;
    Item_Stack coffer;
    ck(Coffer_Payload::pack(slots,coffer),"normal coffer generic packing");
    auto check_coffer=[&](const Item_Stack& reopened){
        std::array<Item_Stack,Coffer_Payload::slots> values{};
        ck(Coffer_Payload::unpack(reopened,values),"normal coffer unpack");
        check_rod(values[1],tested);
        ck(equiv(values[4],signed_book)&&equiv(values[9],map)&&equiv(values[17],enchanted),"signed pages, map ID and enchanted book all intact");
    };
    check_coffer(coffer);

    Inventory bag;bag.set_mode(Game_Mode::Survival);
    constexpr auto hot=Inventory::k_panel_hotbar_start;
    ck(bag.try_add_stack_exact(tested),"normal inventory insertion copies generic rank without scripted slot write");
    check_rod(bag.get_panel_slot(hot),tested);
    *bag.get_panel_slot_mutable(hot+1)=coffer;
    bag.select_index(0);bag.swap_offhand();
    *bag.get_panel_slot_mutable(hot)=enchanted;
    Inventory open;open.set_mode(Game_Mode::Survival);open.deserialize(bag.serialize());
    ck(equiv(open.get_selected_stack(),enchanted),"hotbar owner preserves Lucky Float book");
    check_rod(open.offhand(),tested);check_coffer(open.get_panel_slot(hot+1));
    // Use the real rebound inventory to exercise Fishing_Line's slot/rank guard.
    const auto bind=[&](bool other){
        const auto& stack=other?open.offhand():open.get_selected_stack();
        return Fishing_Line::cast({0,64,0},{0,0,1},other?Fishing_Line::offhand_slot:open.get_selected_index(),
                                  open.fishing_rod_water_call(other),Enchanting::level(stack,future));
    };
    const auto held=[&](const Fishing_Line& line){
        const auto& stack=line.offhand()?open.offhand():open.get_selected_stack();
        return line.still_held(open.get_selected_index(),open.get_selected_block(),open.offhand().type,
                               open.fishing_rod_water_call(line.offhand()),Enchanting::level(stack,future));
    };
    const auto main_book=open.get_selected_stack();
    *open.get_panel_slot_mutable(hot)=original;
    const auto off_line=bind(true),main_line=bind(false);
    ck(off_line.lucky_float_level==1&&main_line.lucky_float_level==0&&held(off_line)&&held(main_line),
       "only the casting hand supplies Lucky Float rank");
    open.swap_offhand();
    ck(!held(off_line)&&!held(main_line),"each same-type rod loses its line on rank-changing hand swap");
    const auto swapped=bind(false);
    open.select_index(1);
    ck(!held(swapped),"switching selected main slot loses line");
    open.select_index(0);
    open.swap_offhand();
    *open.get_panel_slot_mutable(hot)=main_book;
    check_rod(open.offhand(),tested);
    std::cout<<"PASS restored main/offhand cast ownership and changed-rank rod swap (headless line guard)"<<std::endl;
    auto image=World_Transaction::Inventory_Codec::capture(open);
    ck(image.has_value(),"whole Inventory snapshot encoded");
    Inventory checkpoint;ck(World_Transaction::Inventory_Codec::restore(checkpoint,*image),"whole Inventory snapshot reloaded");
    check_rod(checkpoint.offhand(),tested);check_coffer(checkpoint.get_panel_slot(hot+1));
    std::cout<<"PASS binary and owner-text codec, hotbar/offhand, nested ordinary book and map"<<std::endl;

    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[4]=tested;chest.slots[7]=coffer;
    Block_Entity_Map owner,loaded;owner.emplace(glm::ivec3{1,2,3},chest);
    auto file=out/"lucky-float-chest.json";
    ck(Block_Entity_Store::save(file,owner)&&Block_Entity_Store::load(file,loaded),"real chest owner JSON");
    auto& unpacked=loaded.at({1,2,3});
    check_rod(unpacked.slots[4],tested);check_coffer(unpacked.slots[7]);
    std::ifstream json_file(file);
    const std::string encoded_json{std::istreambuf_iterator<char>(json_file),{}};
    const auto mark=encoded_json.find("[15,1]");ck(mark!=std::string::npos,"registered JSON rank pair");
    for(std::string_view invalid_pair:{"[16,1]","[13,1]","[15,0]","[15,4]","[15,1.5]"}){
        auto mutated=encoded_json;mutated.replace(mark,6,invalid_pair);
        const auto corrupt=out/"malformed-chest.json";
        {std::ofstream f(corrupt);f<<mutated;}
        ck(!Block_Entity_Store::load(corrupt,loaded)&&loaded.size()==1,"malformed JSON fails without replacing live owner");
        check_rod(loaded.at({1,2,3}).slots[4],tested);
    }

    std::ostringstream carrier;
    Carrier_Save::write(carrier,{1.f,65.f,2.f},10.f,&chest);
    std::istringstream carrier_input(carrier.str());Carrier_Save::Record cart;
    ck(Carrier_Save::read(carrier_input,cart,1300),"real carrier owner persistence");
    check_rod(cart.cargo.slots[4],tested);check_coffer(cart.cargo.slots[7]);

    Dropped_Item drop;drop.stack=tested;
    std::ostringstream drop_out;ck(Dropped_Item_Codec::write(drop_out,drop),"physical item owner text");
    std::istringstream drop_in(drop_out.str());Dropped_Item dropped;
    ck(Dropped_Item_Codec::read(drop_in,dropped),"restore physical item");
    check_rod(dropped.stack,tested);

    using namespace Wild_Mob_Save;
    Item_Stack armor{B::Iron_Helmet,1};armor.enchant_deep_breath=3;armor.enchant_depth_grip=1;
    auto dispensed=armor;Mob_Equipment gear;
    ck(gear.equip_armor_from(dispensed)&&dispensed.is_empty(),"ordinary recoverable helmet admission");
    Record zombie;zombie.group=Group::Hostile;zombie.kind=0;zombie.hp=20;zombie.position={12.f,64.f,-7.f};
    capture_equipment(zombie,gear);
    ck(!zombie.equipment_extra.empty()&&zombie.recoverable_armor==1,"armored mob retains attachment even without damage/name");
    std::ostringstream ar;Wild_Mob_Save::write(ar,zombie,10);
    std::istringstream armor_input(ar.str());Record loaded_zombie;
    ck(Wild_Mob_Save::read(armor_input,loaded_zombie,10)&&valid_equipment(loaded_zombie),"rank-only saved wild armor wire");
    Mob_Equipment restored_gear;
    ck(restore_equipment(loaded_zombie,restored_gear)&&restored_gear.recoverable_armor==1&&
       equiv(restored_gear.get(Mob_Equipment_Slot::Helmet),armor),"rank-only recovery preserves both inherited ranks");
    std::cout<<"PASS chest, coffer, carrier, dropped-item, enchanted-only recoverable mob armor retain all relevant fields"<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
