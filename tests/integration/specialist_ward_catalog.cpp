// Exact Stage132/133 parity for old encodings and unchanged offer families.
// Standalone test uses -DOC_SPECIALIST_WARD_STUB_BLOCKS with real Inventory.cpp.
// 'baseline' prints ordered records for SHA comparison.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#ifndef OC_WARD_BASELINE
#include "world/enchanting/Armor_Wards.h"
#endif
#ifndef OC_SPECIALIST_WARD_STUB_BLOCKS
#include "rendering/atlas/Atlas_Registry.h"
#endif
#include "world/crafting/Recipe.h"
#include "world/crafting/Smelting.h"
#include "world/storage/Inventory_Codec.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Container_Session.h"
#include <cassert>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string_view>
using B=Block_Types;
using K=Enchanting::Kind;
constexpr auto ward=K(19);
constexpr B sword=B(95),pick=B(92);
#ifdef OC_SPECIALIST_WARD_STUB_BLOCKS
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
    auto& s=m_properties[unsigned(sword)];s.max_durability=250;s.tool_type=Tool_Type::Sword;
    auto& p=m_properties[unsigned(pick)];p.max_durability=250;p.tool_type=Tool_Type::Pickaxe;
    auto& h=m_properties[unsigned(B::Iron_Helmet)];h.max_durability=165;h.armor_slot=Armor_Slot::Head;h.armor_points=2;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=64;
    m_properties[unsigned(B::Bow)].max_durability=384;
    auto& boot=m_properties[unsigned(B::Iron_Boots)];boot.max_durability=195;boot.armor_slot=Armor_Slot::Feet;boot.armor_points=2;
    auto& chest=m_properties[unsigned(B::Iron_Chestplate)];chest.max_durability=240;chest.armor_slot=Armor_Slot::Chest;chest.armor_points=6;
    auto& legs=m_properties[unsigned(B::Iron_Leggings)];legs.max_durability=225;legs.armor_slot=Armor_Slot::Legs;legs.armor_points=5;
    auto& wing=m_properties[unsigned(B::Rift_Airfoil)];wing.max_durability=146;wing.armor_slot=Armor_Slot::Chest;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry reg;return reg;}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t<m_properties.size()?t:0);}
Block_ID Block_Registry::get_block_id(const std::string& name)const {
    for(unsigned i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(B)const{return nullptr;}
float Smelting_Registry::get_fuel_time(B)const{return 0;}
#endif
static void prior(){
    const auto name=[](std::string_view text){
        unsigned len=unsigned(text.size());for(unsigned i=0;i<4;++i)std::cout.put(char(len>>(8*i)));
        std::cout<<text;
    };
    for(auto t:{B::Bow,B::Fishing_Rod,B::Enchanted_Book,B::Iron_Helmet,B::Iron_Boots,B::Iron_Chestplate,B::Iron_Leggings,sword,pick}){
        for(unsigned id=0;id<=18;++id)for(int rank:{1,3,5}){
            Item_Stack item{t,1,t==B::Enchanted_Book?0:8};item.custom_name="baseline old";
            const bool apply=Enchanting::apply(item,K(id),rank);
            std::cout.put(char(apply));
            const auto packed=World_Transaction::item_bytes(item);
            std::cout.put(char(bool(packed)));if(!packed)continue;name(*packed);
            const auto restored=World_Transaction::item_state(*packed);assert(restored);
            Inventory inv;*inv.get_panel_slot_mutable(27)=*restored;name(inv.serialize());
        }
    }
    // Armor and books intentionally gain an offer candidate; no other draw
    // family, tier price or seed distribution may change.
    for(auto t:{sword,pick,B::Fishing_Rod,B::Bow})for(int tier=1;tier<=4;++tier)
      for(unsigned seed=0;seed<1024;++seed)
        for(const auto& o:Enchanting::offers({t,1},tier,seed)){
            for(int value:{int(o.kind),o.level,o.required_level,o.xp_cost,o.lapis_cost,int(o.available)})
                std::cout.put(char(value));
        }
}
static void roundtrip(const Item_Stack& boots){
    const auto bytes=World_Transaction::item_bytes(boots);assert(bytes&&uint8_t(bytes->at(0))==104&&uint8_t(bytes->at(3))==103);
    auto actual=World_Transaction::item_state(*bytes);
    assert(actual&&Enchanting::level(*actual,ward)==4&&Enchanting::level(*actual,K::Feather_Falling)==3
      &&
      actual->damage==boots.damage&&actual->anvil_work==boots.anvil_work&&actual->custom_name==boots.custom_name);
    std::string invalid=*bytes;
    const auto byte=invalid.find(std::string("\x13\x04",2));
    assert(byte!=std::string::npos);invalid[byte+1]=char(5);
    assert(!World_Transaction::item_state(invalid));
    invalid=*bytes;invalid[byte]=char(31);
    assert(!World_Transaction::item_state(invalid));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)=boots;inv.swap_offhand();
    *inv.get_panel_slot_mutable(27)=boots;
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);const auto serialized=inv.serialize();
    reopen.deserialize(serialized);
    if(Enchanting::level(reopen.get_selected_stack(),ward)!=4||Enchanting::level(reopen.offhand(),ward)!=4)
        std::cerr<<"TEXT SAVE BEFORE:\n"<<serialized<<"TEXT SAVE AFTER:\n"<<reopen.serialize();
    assert(Enchanting::level(reopen.get_selected_stack(),ward)==4&&Enchanting::level(reopen.offhand(),ward)==4);
    auto binary=World_Transaction::Inventory_Codec::capture(inv);assert(binary);
    Inventory reopen2;assert(World_Transaction::Inventory_Codec::restore(reopen2,*binary));
    assert(Enchanting::level(reopen2.get_selected_stack(),ward)==4&&Enchanting::level(reopen2.offhand(),ward)==4);
    std::array<Item_Stack,Coffer_Payload::slots> stacks{};stacks.front()=boots;
    Item_Stack coffer;assert(Coffer_Payload::pack(stacks,coffer));
    auto packed=World_Transaction::item_bytes(coffer);assert(packed);
    auto restored=World_Transaction::item_state(*packed);assert(restored);
    stacks={};assert(Coffer_Payload::unpack(*restored,stacks));
    assert(Enchanting::level(stacks.front(),ward)==4&&stacks.front().custom_name==boots.custom_name);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("oc-specialist-ward-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    Block_Entity_Map src,dst;
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=boots;src.emplace(glm::ivec3(1,2,3),std::move(chest));
    const auto path=dir/"chest.json";
    assert(Block_Entity_Store::save(path,src)&&Block_Entity_Store::load(path,dst));
    assert(Enchanting::level(dst.begin()->second.slots[0],ward)==4&&dst.begin()->second.slots[0].custom_name==boots.custom_name);
    fs::remove_all(dir);
}


#ifndef OC_WARD_BASELINE
static void test_bristle(){
    using namespace Enchanting;
    constexpr auto k=K(23);
    assert(definition(k)&&definition(k)->table&&definition(k)->maximum==3&&
           definition(k)->eligible==Eligible::Ward_Armor&&definition(k)->exclusion==Exclusion_Group::None);
    for(const auto item:{sword,pick,B::Bow,B::Rift_Airfoil,B(1015)})
        assert(!supports(k,{item,1}));
    Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(1607);
    Item_Stack lapis{B::Lapis_Lazuli,8},book{B::Book,1};
    bool bought=false;
    for(uint32_t seed=0;!bought&&seed<8192;++seed){
        const auto list=offers(book,2,seed);
        for(unsigned index=0;index<3;++index){
            auto row=list[index];if(row.kind!=k||row.level!=3||!row.available)continue;
            const auto old=seed;
            const auto xp=payer.xp_level();
            assert(!purchase(book,lapis,payer,2,seed,int(index),seed+1,row)&&lapis.count==8);
            assert(purchase(book,lapis,payer,2,seed,int(index),old,row)&&payer.xp_level()==xp-row.xp_cost);
            assert(book.type==B::Enchanted_Book&&level(book,k)==3&&lapis.count==8-row.lapis_cost);
            bought=true;break;
        }
    }
    assert(bought);
    Item_Stack chest{B::Iron_Chestplate,1,5};assert(apply(chest,K::Heat_Ward,2));
    const auto result=Anvil::offer(chest,book);
    assert(result.cost>0&&result.donor_count==1&&result.result.damage==5&&
           level(result.result,k)==3&&level(result.result,K::Heat_Ward)==2);
    const auto data=World_Transaction::item_bytes(result.result);assert(data);
    const auto restored=World_Transaction::item_state(*data);
    assert(restored&&same_ranks(*restored,result.result));
    Inventory worn;worn.set_mode(Game_Mode::Survival);
    *worn.get_panel_slot_mutable(27)=result.result;assert(!worn.strongest_bristle_ward());
    auto head=Item_Stack{B::Iron_Helmet,1};assert(apply(head,k,3)&&apply(head,K::Protection,1));
    assert(worn.equip_armor_from(head));
    auto on=result.result;assert(worn.equip_armor_from(on));
    const auto first=worn.strongest_bristle_ward();assert((first==Bristle_Ward::Choice{0,3}));
    const auto armor_points_before=worn.armor_points();
    const auto heat_before=worn.armor_ward_points(Armor_Wards::Source::Fire);
    worn.wear_bristle_ward(first->slot);worn.damage_armor(1);
    assert(worn.get_armor_slot(0).damage==3&&worn.get_armor_slot(1).damage==6&&
           heat_before==worn.armor_ward_points(Armor_Wards::Source::Fire)&&armor_points_before==worn.armor_points());
    const auto checkpoint=worn.serialize();
    Inventory reopened;reopened.set_mode(Game_Mode::Survival);reopened.deserialize(checkpoint);
    assert(reopened.serialize()==checkpoint&&(reopened.strongest_bristle_ward()==first));
    reopened.set_mode(Game_Mode::Creative);
    reopened.wear_bristle_ward(0);
    assert(!reopened.strongest_bristle_ward()&&reopened.get_armor_slot(0).damage==3);
    auto last=Item_Stack{B::Iron_Helmet,1,164};assert(apply(last,k,1));
    Inventory fragile;fragile.set_mode(Game_Mode::Survival);assert(fragile.equip_armor_from(last));
    fragile.wear_bristle_ward(0);fragile.damage_armor(1);
    assert(fragile.get_armor_slot(0).is_empty()&&!fragile.strongest_bristle_ward());
    std::cout<<"PASS rank23 paid book, real anvil III, stable tie, selected extra wear and break, old wards unchanged, text/packed roundtrip.\n";
}
#endif

int main(int argc,char** argv){
#ifndef OC_SPECIALIST_WARD_STUB_BLOCKS
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
#endif
    if(argc==2&&std::string_view(argv[1])=="baseline"){prior();return 0;}
#ifndef OC_WARD_BASELINE
    test_bristle();
    using namespace Enchanting;
    constexpr K ordinary=K::Protection;
    constexpr K heat=K(19),projectile=K(20),blast=K(21),feather=K::Feather_Falling;
    for(const K a:{ordinary,heat,projectile,blast})for(const K b:{ordinary,heat,projectile,blast}){
        if(a==b)continue;
        Item_Stack worn{B::Iron_Boots,1,4}, book{B::Book,1};
        assert(apply(worn,a,4)&&apply(book,b,4));
        assert(!supports(b,worn)&&Anvil::offer(worn,book).result.is_empty());
        assert(apply(worn,feather,3));
        Item_Stack conflict{B::Book,1};assert(apply(conflict,a,3)&&!apply(conflict,b,1));
        assert(Anvil::offer(conflict,book).result.is_empty());
    }
    for(const K k:{heat,projectile,blast}){
        auto d=definition(k);
        assert(d&&d->table&&d->maximum==4&&d->eligible==Eligible::Ward_Armor&&d->exclusion==Exclusion_Group::Armor_Protection);
        for(auto t:{B::Bow,B::Fishing_Rod,B::Stone,B::Arrow,sword,pick})assert(!supports(k,{t,1}));
        for(auto t:{B::Iron_Helmet,B::Iron_Chestplate,B::Iron_Leggings,B::Iron_Boots,B::Book,B::Enchanted_Book})
            assert(supports(k,{t,1}));
        Item_Stack initial_book{B::Book,1};assert(apply(initial_book,k,1));
        Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(1607);
        Item_Stack lapis{B::Lapis_Lazuli,3}, fresh{B::Iron_Boots,1};
        uint32_t seed=0;int slot=-1;
        for(;seed<10000&&slot<0;++seed){
            const auto list=offers(fresh,4,seed);
            for(int j=0;j<3;++j)if(list[j].kind==k&&list[j].available&&list[j].required_level<=payer.xp_level())slot=j;
        }
        assert(slot>=0);--seed;const auto o=offers(fresh,4,seed)[slot];
        const auto initial=payer.xp_level(),lapis_initial=lapis.count;const auto old=seed;
        assert(!purchase(fresh,lapis,payer,4,seed,slot,old+1,o));
        assert(payer.xp_level()==initial&&lapis.count==lapis_initial&&seed==old);
        assert(purchase(fresh,lapis,payer,4,seed,slot,old,o));
        assert(level(fresh,k)==o.level&&payer.xp_level()==initial-o.xp_cost&&lapis.count==lapis_initial-o.lapis_cost&&seed!=old);
        assert(!purchase(fresh,lapis,payer,4,seed,slot,old,o));
    }
    assert(definition(ordinary)->exclusion==Exclusion_Group::Armor_Protection);
    assert(!supports(heat,{B::Rift_Airfoil,1}));
    assert(definition(feather)->exclusion!=Exclusion_Group::Armor_Protection);
    Inventory mixed;mixed.set_mode(Game_Mode::Survival);
    const auto suit=[&](B t,K k,int n,bool equip){
        Item_Stack piece{t,1};assert(apply(piece,k,n));
        if(equip)assert(mixed.equip_armor_from(piece)&&piece.is_empty());
        else *mixed.get_panel_slot_mutable(27)=piece;
    };
    suit(B::Iron_Boots,heat,4,false);
    using S=Armor_Wards::Source;
    assert(mixed.armor_ward_points(S::Fire)==0&&mixed.armor_ward_points(S::Projectile)==0&&mixed.armor_ward_points(S::Blast)==0);
    suit(B::Iron_Helmet,heat,4,true);suit(B::Iron_Boots,heat,4,true);
    suit(B::Iron_Chestplate,projectile,3,true);suit(B::Iron_Leggings,blast,2,true);
    assert(mixed.armor_ward_points(S::Fire)==16&&mixed.armor_ward_points(S::Projectile)==6&&mixed.armor_ward_points(S::Blast)==4);
    const auto snap=World_Transaction::Inventory_Codec::capture(mixed);assert(snap);
    Inventory restored;assert(World_Transaction::Inventory_Codec::restore(restored,*snap));
    assert(restored.armor_ward_points(S::Fire)==16&&restored.armor_ward_points(S::Projectile)==6&&restored.armor_ward_points(S::Blast)==4);
    mixed.set_mode(Game_Mode::Creative);assert(mixed.armor_ward_points(S::Fire)==0);
    Inventory cap;cap.set_mode(Game_Mode::Survival);
    for(auto t:{B::Iron_Helmet,B::Iron_Chestplate,B::Iron_Leggings,B::Iron_Boots}){
        Item_Stack armor{t,1};assert(apply(armor,heat,4)&&cap.equip_armor_from(armor));
    }
    assert(cap.armor_ward_points(S::Fire)==20&&cap.armor_ward_points(S::Blast)==0);
    Item_Stack malformed{B::Iron_Boots,1};assert(apply(malformed,heat,4));
    malformed.enchant_protection=1;
    assert(!valid_registered_ranks(malformed)&&!World_Transaction::item_bytes(malformed));
    malformed.enchant_protection=0;
    set_rank_unchecked(malformed,*definition(projectile),1);
    assert(!valid_registered_ranks(malformed)&&!World_Transaction::item_bytes(malformed));
    Inventory worn_out;worn_out.set_mode(Game_Mode::Survival);
    Item_Stack exhausted{B::Iron_Helmet,1};assert(apply(exhausted,blast,4));
    exhausted.damage=effective_max_durability(exhausted);
    assert(worn_out.equip_armor_from(exhausted)&&worn_out.armor_ward_points(S::Blast)==0);
    Item_Stack book{B::Book,1};assert(apply(book,heat,99));
    auto transfer=Anvil::offer({B::Iron_Boots,1,7},book,std::string("Ward, QA"));
    assert(transfer.cost==5&&transfer.donor_count==1&&transfer.result.damage==7&&transfer.result.anvil_work==1);
    assert(level(transfer.result,heat)==4&&apply(transfer.result,feather,3));
    roundtrip(transfer.result);
    std::cout<<"PASS three Armor IV wards, reciprocal family, Feather compatible, real table/anvil and text/binary/chest/coffer.\n";
#endif
}
