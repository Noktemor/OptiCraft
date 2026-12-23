// Exact Stage131/132 parity for old encodings and unchanged offer families.
// Standalone test uses -DOC_EMBER_TRAIL_STUB_BLOCKS with real Inventory.cpp.
// 'baseline' prints ordered records for SHA comparison.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#ifndef OC_EMBER_TRAIL_STUB_BLOCKS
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
constexpr auto ember=K(18);
constexpr B sword=B(95),pick=B(92);
#ifdef OC_EMBER_TRAIL_STUB_BLOCKS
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
        for(unsigned id=0;id<=17;++id)for(int rank:{1,3,5}){
            Item_Stack item{t,1,t==B::Enchanted_Book?0:8};item.custom_name="baseline old";
            const bool apply=Enchanting::apply(item,K(id),rank);
            std::cout.put(char(apply));
            const auto packed=World_Transaction::item_bytes(item);
            std::cout.put(char(bool(packed)));if(!packed)continue;name(*packed);
            const auto restored=World_Transaction::item_state(*packed);assert(restored);
            Inventory inv;*inv.get_panel_slot_mutable(27)=*restored;name(inv.serialize());
        }
    }
    // Bow and books intentionally gain an offer candidate; no other draw
    // family, tier price or seed distribution may change.
    for(auto t:{sword,pick,B::Iron_Helmet,B::Fishing_Rod,B::Iron_Boots})for(int tier=1;tier<=4;++tier)
      for(unsigned seed=0;seed<1024;++seed)
        for(const auto& o:Enchanting::offers({t,1},tier,seed)){
            for(int value:{int(o.kind),o.level,o.required_level,o.xp_cost,o.lapis_cost,int(o.available)})
                std::cout.put(char(value));
        }
}
static void roundtrip(const Item_Stack& bow){
    const auto bytes=World_Transaction::item_bytes(bow);assert(bytes&&uint8_t(bytes->at(0))==104&&uint8_t(bytes->at(3))==103);
    auto actual=World_Transaction::item_state(*bytes);
    assert(actual&&Enchanting::level(*actual,ember)==1&&Enchanting::level(*actual,K::Strong_Draw)==3
      &&Enchanting::level(*actual,K(16))==1&&
      actual->damage==bow.damage&&actual->anvil_work==bow.anvil_work&&actual->custom_name==bow.custom_name);
    std::string invalid=*bytes;
    const auto byte=invalid.find(std::string("\x12\x01",2));
    assert(byte!=std::string::npos);invalid[byte+1]=char(2);
    assert(!World_Transaction::item_state(invalid));
    invalid=*bytes;invalid[byte]=char(31);
    assert(!World_Transaction::item_state(invalid));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)=bow;inv.swap_offhand();
    *inv.get_panel_slot_mutable(27)=bow;
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);const auto serialized=inv.serialize();
    reopen.deserialize(serialized);
    if(Enchanting::level(reopen.get_selected_stack(),ember)!=1||Enchanting::level(reopen.offhand(),ember)!=1)
        std::cerr<<"TEXT SAVE BEFORE:\n"<<serialized<<"TEXT SAVE AFTER:\n"<<reopen.serialize();
    assert(Enchanting::level(reopen.get_selected_stack(),ember)==1&&Enchanting::level(reopen.offhand(),ember)==1);
    auto binary=World_Transaction::Inventory_Codec::capture(inv);assert(binary);
    Inventory reopen2;assert(World_Transaction::Inventory_Codec::restore(reopen2,*binary));
    assert(Enchanting::level(reopen2.get_selected_stack(),ember)==1&&Enchanting::level(reopen2.offhand(),ember)==1);
    std::array<Item_Stack,Coffer_Payload::slots> stacks{};stacks.front()=bow;
    Item_Stack coffer;assert(Coffer_Payload::pack(stacks,coffer));
    auto packed=World_Transaction::item_bytes(coffer);assert(packed);
    auto restored=World_Transaction::item_state(*packed);assert(restored);
    stacks={};assert(Coffer_Payload::unpack(*restored,stacks));
    assert(Enchanting::level(stacks.front(),ember)==1&&stacks.front().custom_name==bow.custom_name);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("oc-ember-trail-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    Block_Entity_Map src,dst;
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=bow;src.emplace(glm::ivec3(1,2,3),std::move(chest));
    const auto path=dir/"chest.json";
    assert(Block_Entity_Store::save(path,src)&&Block_Entity_Store::load(path,dst));
    assert(Enchanting::level(dst.begin()->second.slots[0],ember)==1&&dst.begin()->second.slots[0].custom_name==bow.custom_name);
    fs::remove_all(dir);
}

#ifndef OC_EMBER_BASELINE
static void blade_ember_catalog(){
    using namespace Enchanting;
    constexpr auto blade=K(22);
    const auto* d=definition(blade);
    assert(d&&d->eligible==Eligible::Sword&&d->table&&d->maximum==2&&d->legacy==nullptr);
    assert(!supports(blade,{B::Bow,1})&&!supports(blade,{pick,1})&&!supports(blade,{sword,2})&&
           !supports(blade,{sword,1,250})&&supports(blade,{sword,1,249}));
    auto paid=[&](B material,int rank,int table) {
        Item_Stack item{material,1};
        Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(5000);
        const int xp=payer.xp_level();
        Item_Stack lapis{B::Lapis_Lazuli,12};
        for(uint32_t rng=0;rng<4096;++rng){
            const auto row=offers(item,table,rng);
            for(int index=0;index<3;++index){
                const auto& candidate=row[index];
                if(!candidate.available||candidate.kind!=blade||candidate.level!=rank)continue;
                const auto old=rng;
                assert(!purchase(item,lapis,payer,table,rng,index,old^0x10000u,candidate));
                assert(payer.xp_level()==xp&&lapis.count==12&&level(item,blade)==0);
                assert(purchase(item,lapis,payer,table,rng,index,old,candidate));
                assert(level(item,blade)==rank&&rng!=old&&lapis.count==12-candidate.lapis_cost&&
                       payer.xp_level()==xp-candidate.xp_cost);
                return item;
            }
        }
        assert(false);return item;
    };
    const auto book=paid(B::Book,1,1);
    auto item=paid(sword,1,1);
    assert(book.type==B::Enchanted_Book&&apply(item,K::Wide_Swing,2));
    item.damage=7;
    const auto transferred=Anvil::offer(item,book,std::string("Blade Ember sample"));
    assert(transferred.cost>0&&transferred.donor_count==1&&transferred.result.damage==7&&
           level(transferred.result,blade)==2&&level(transferred.result,K::Wide_Swing)==2);
    assert(level(paid(sword,2,4),blade)==2);
    for(const auto& before:{book,transferred.result}){
        const auto packed=World_Transaction::item_bytes(before);assert(packed);
        auto restored=World_Transaction::item_state(*packed);
        assert(restored&&same_ranks(before,*restored)&&restored->damage==before.damage);
        Inventory source;*source.get_panel_slot_mutable(27)=before;source.swap_offhand();
        const auto text=source.serialize();Inventory dest;dest.deserialize(text);
        assert(dest.serialize()==text&&same_ranks(before,dest.offhand()));
    }
    Item_Stack no_ranks{sword,1};
    assert(!restore_rank_rows(no_ranks,std::array<Rank_Row,1>{{{22,3}}})&&!has_rank_data(no_ranks));
    Item_Stack invalid_bow{B::Bow,1};
    assert(!restore_rank_rows(invalid_bow,std::array<Rank_Row,1>{{{22,1}}}));
    std::cout<<"PASS ID22 I/II, physical sword, paid table and anvil, stale rollback, old catalog route, text and packed offhand features.\n";
}
#endif

int main(int argc,char** argv){
#ifndef OC_EMBER_TRAIL_STUB_BLOCKS
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
#endif
    if(argc==2&&std::string_view(argv[1])=="baseline"){prior();return 0;}
#ifndef OC_EMBER_BASELINE
    using namespace Enchanting;
    const auto d=definition(ember);
    assert(d&&unsigned(d->id)==18&&d->maximum==1&&d->table&&d->eligible==Eligible::Bow&&d->conflicts==K::Invalid);
    for(auto t:{B::Fishing_Rod,B::Stone,B::Arrow,B::Iron_Helmet,B::Iron_Boots,sword,pick})
        assert(!supports(ember,{t,1}));
    Item_Stack book{B::Book,1},regular{B::Bow,1,7},sparking{B::Bow,1};
    assert(apply(book,ember,9)&&level(book,ember)==1&&!apply(book,ember,2));
    assert(apply(regular,K(16),1)&&apply(sparking,K::Mending,1));
    assert(supports(ember,regular)&&supports(ember,sparking)&&apply(sparking,ember,1));
    assert(!supports(K(16),sparking));
    auto transfer=Anvil::offer(regular,book,std::string("Ember, QA"));
    assert(transfer.cost==2&&transfer.donor_count==1&&transfer.result.damage==7&&transfer.result.anvil_work==1);
    assert(level(transfer.result,ember)==1&&level(transfer.result,K(16))==1&&apply(transfer.result,K::Strong_Draw,3));
    roundtrip(transfer.result);

    Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(1607);
    Item_Stack lapis{B::Lapis_Lazuli,3},fresh{B::Bow,1};
    uint32_t seed=0;int slot=-1;
    for(;seed<10000&&slot<0;++seed){
        const auto list=offers(fresh,4,seed);
        for(int j=0;j<3;++j)if(list[j].kind==ember&&list[j].available&&list[j].required_level<=payer.xp_level())slot=j;
    }
    assert(slot>=0);--seed;
    const auto offer=offers(fresh,4,seed)[slot];
    const auto initial=payer.xp_level(),lapis_initial=lapis.count;const auto old=seed;
    assert(!purchase(fresh,lapis,payer,4,seed,slot,old+1,offer));
    assert(payer.xp_level()==initial&&lapis.count==lapis_initial&&seed==old);
    assert(purchase(fresh,lapis,payer,4,seed,slot,old,offer));
    assert(level(fresh,ember)==1&&payer.xp_level()==initial-offer.xp_cost&&lapis.count==lapis_initial-offer.lapis_cost&&seed!=old);
    assert(!purchase(fresh,lapis,payer,4,seed,slot,old,offer));
    std::cout<<"PASS ID18, max I, Bow-only, compatible with ID16/Mending separately, real table/anvil, text/binary/chest/coffer.\n";
    blade_ember_catalog();
#endif
}
