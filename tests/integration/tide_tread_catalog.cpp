// Exact Stage130/131 parity for old encodings and unchanged offer families.
// Standalone test uses -DOC_TIDE_TREAD_STUB_BLOCKS with real Inventory.cpp.
// 'baseline' prints ordered records for SHA comparison.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#ifndef OC_TIDE_TREAD_STUB_BLOCKS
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
constexpr auto tide=K(17);
constexpr B sword=B(95),pick=B(92);
#ifdef OC_TIDE_TREAD_STUB_BLOCKS
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
    auto& s=m_properties[unsigned(sword)];s.max_durability=250;s.tool_type=Tool_Type::Sword;
    auto& p=m_properties[unsigned(pick)];p.max_durability=250;p.tool_type=Tool_Type::Pickaxe;
    auto& h=m_properties[unsigned(B::Iron_Helmet)];h.max_durability=165;h.armor_slot=Armor_Slot::Head;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=64;
    m_properties[unsigned(B::Bow)].max_durability=384;
    auto& boot=m_properties[unsigned(B::Iron_Boots)];boot.max_durability=195;boot.armor_slot=Armor_Slot::Feet;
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
    for(auto t:{B::Bow,B::Fishing_Rod,B::Enchanted_Book,B::Iron_Helmet,B::Iron_Boots,sword,pick}){
        for(unsigned id=0;id<=16;++id)for(int rank:{1,3,5}){
            Item_Stack item{t,1,t==B::Enchanted_Book?0:8};item.custom_name="baseline old";
            const bool apply=Enchanting::apply(item,K(id),rank);
            std::cout.put(char(apply));
            const auto packed=World_Transaction::item_bytes(item);
            std::cout.put(char(bool(packed)));if(!packed)continue;name(*packed);
            const auto restored=World_Transaction::item_state(*packed);assert(restored);
            Inventory inv;*inv.get_panel_slot_mutable(27)=*restored;name(inv.serialize());
        }
    }
    // Boots and books intentionally gain an offer candidate; no other draw
    // family, tier price or seed distribution may change.
    for(auto t:{sword,pick,B::Iron_Helmet,B::Fishing_Rod,B::Bow})for(int tier=1;tier<=4;++tier)
      for(unsigned seed=0;seed<1024;++seed)
        for(const auto& o:Enchanting::offers({t,1},tier,seed)){
            for(int value:{int(o.kind),o.level,o.required_level,o.xp_cost,o.lapis_cost,int(o.available)})
                std::cout.put(char(value));
        }
}
static void roundtrip(const Item_Stack& boots){
    const auto bytes=World_Transaction::item_bytes(boots);assert(bytes&&uint8_t(bytes->at(0))==104&&uint8_t(bytes->at(3))==103);
    auto actual=World_Transaction::item_state(*bytes);
    assert(actual&&Enchanting::level(*actual,tide)==3&&Enchanting::level(*actual,K::Feather_Falling)==3&&
      actual->damage==boots.damage&&actual->anvil_work==boots.anvil_work&&actual->custom_name==boots.custom_name);
    std::string invalid=*bytes;
    const auto byte=invalid.find(std::string("\x11\x03",2));
    assert(byte!=std::string::npos);invalid[byte+1]=char(4);
    assert(!World_Transaction::item_state(invalid));
    invalid=*bytes;invalid[byte]=char(31);
    assert(!World_Transaction::item_state(invalid));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)=boots;inv.swap_offhand();
    *inv.get_panel_slot_mutable(27)=boots;
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);const auto serialized=inv.serialize();
    reopen.deserialize(serialized);
    assert(Enchanting::level(reopen.get_selected_stack(),tide)==3&&Enchanting::level(reopen.offhand(),tide)==3);
#ifndef OC_TIDE_BASELINE
    assert(inv.equipped_tide_tread()==0);
    Item_Stack worn=boots;assert(inv.equip_armor_from(worn)&&worn.is_empty());
    assert(inv.equipped_tide_tread()==3&&!inv.get_armor_slot(3).is_empty());
    const auto worn_text=inv.serialize();
    Inventory reopened_worn;reopened_worn.set_mode(Game_Mode::Survival);reopened_worn.deserialize(worn_text);
    assert(reopened_worn.equipped_tide_tread()==3);
#endif
    auto binary=World_Transaction::Inventory_Codec::capture(inv);assert(binary);
    Inventory reopen2;assert(World_Transaction::Inventory_Codec::restore(reopen2,*binary));
    assert(Enchanting::level(reopen2.get_selected_stack(),tide)==3&&Enchanting::level(reopen2.offhand(),tide)==3);
#ifndef OC_TIDE_BASELINE
    assert(reopen2.equipped_tide_tread()==3 && reopen2.get_armor_slot(3).damage==boots.damage);
#endif
    std::array<Item_Stack,Coffer_Payload::slots> stacks{};stacks.front()=boots;
    Item_Stack coffer;assert(Coffer_Payload::pack(stacks,coffer));
    auto packed=World_Transaction::item_bytes(coffer);assert(packed);
    auto restored=World_Transaction::item_state(*packed);assert(restored);
    stacks={};assert(Coffer_Payload::unpack(*restored,stacks));
    assert(Enchanting::level(stacks.front(),tide)==3&&stacks.front().custom_name==boots.custom_name);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("oc-tide-tread-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    Block_Entity_Map src,dst;
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=boots;src.emplace(glm::ivec3(1,2,3),std::move(chest));
    const auto path=dir/"chest.json";
    assert(Block_Entity_Store::save(path,src)&&Block_Entity_Store::load(path,dst));
    assert(Enchanting::level(dst.begin()->second.slots[0],tide)==3&&dst.begin()->second.slots[0].custom_name==boots.custom_name);
    fs::remove_all(dir);
}

int main(int argc,char** argv){
#ifndef OC_TIDE_TREAD_STUB_BLOCKS
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
#endif
    if(argc==2&&std::string_view(argv[1])=="baseline"){prior();return 0;}
#ifndef OC_TIDE_BASELINE
    using namespace Enchanting;
    const auto frost=K(9);
    auto d=definition(tide);
    assert(d&&unsigned(d->id)==17&&d->maximum==3&&d->table&&d->eligible==Eligible::Feet&&d->conflicts==frost);
    assert(definition(frost)->conflicts==tide);
    for(auto t:{B::Fishing_Rod,B::Stone,B::Arrow,B::Iron_Helmet,B::Bow,sword,pick})
        assert(!supports(tide,{t,1}));
    Item_Stack boots{B::Iron_Boots,1,11},frosted{B::Iron_Boots,1,11},book{B::Book,1},ice{B::Book,1};
    assert(apply(book,tide,9)&&apply(ice,frost,2)&&apply(frosted,frost,2)&&apply(boots,tide,9));
    assert(level(boots,tide)==3&&!apply(boots,tide,4));
    assert(!supports(frost,boots)&&!supports(tide,frosted));
    assert(Anvil::offer(boots,ice).result.is_empty()&&Anvil::offer(frosted,book).result.is_empty());
    assert(Anvil::offer(book,ice).result.is_empty()&&Anvil::offer(ice,book).result.is_empty());
    auto transfer=Anvil::offer({B::Iron_Boots,1,7},book,std::string("Tide, QA"));
    assert(transfer.cost==4&&transfer.donor_count==1&&transfer.result.damage==7&&transfer.result.anvil_work==1);
    assert(level(transfer.result,tide)==3&&apply(transfer.result,K::Feather_Falling,3));
    roundtrip(transfer.result);
    Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(1607);
    Item_Stack lapis{B::Lapis_Lazuli,3}, fresh{B::Iron_Boots,1};
    uint32_t seed=0;int slot=-1;
    for(;seed<10000&&slot<0;++seed){
        const auto candidate=offers(fresh,4,seed);
        for(int j=0;j<3;++j)if(candidate[j].kind==tide&&candidate[j].available&&candidate[j].required_level<=payer.xp_level())slot=j;
    }
    assert(slot>=0);--seed;
    const auto offer=offers(fresh,4,seed)[slot];
    const auto initial=payer.xp_level(),lapis_initial=lapis.count;const auto old=seed;
    assert(!purchase(fresh,lapis,payer,4,seed,slot,old+1,offer));
    assert(payer.xp_level()==initial&&lapis.count==lapis_initial&&seed==old);
    assert(purchase(fresh,lapis,payer,4,seed,slot,old,offer));
    assert(level(fresh,tide)==offer.level&&payer.xp_level()==initial-offer.xp_cost&&lapis.count==lapis_initial-offer.lapis_cost&&seed!=old);
    assert(!purchase(fresh,lapis,payer,4,seed,slot,old,offer));
    for(unsigned s=0;s<512;++s)for(const auto& o:offers(frosted,4,s))assert(o.kind!=tide);
    std::cout<<"PASS ID17, max III, feet-only and reciprocal Frost Step, genuine table/anvil, text/binary/chest/coffer.\n";
#endif
}
