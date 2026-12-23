// Exact Stage128/129 parity for old encodings and unchanged offer families.
// Standalone test uses -DOC_SECOND_FLIGHT_STUB_BLOCKS with real Inventory.cpp.
// 'baseline' prints ordered records for SHA comparison.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#ifndef OC_SECOND_FLIGHT_STUB_BLOCKS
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
constexpr auto flight=K(16);
constexpr B sword=B(95),pick=B(92);
#ifdef OC_SECOND_FLIGHT_STUB_BLOCKS
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
    auto& s=m_properties[unsigned(sword)];s.max_durability=250;s.tool_type=Tool_Type::Sword;
    auto& p=m_properties[unsigned(pick)];p.max_durability=250;p.tool_type=Tool_Type::Pickaxe;
    auto& h=m_properties[unsigned(B::Iron_Helmet)];h.max_durability=165;h.armor_slot=Armor_Slot::Head;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=64;
    m_properties[unsigned(B::Bow)].max_durability=384;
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
    for(auto t:{B::Bow,B::Fishing_Rod,B::Enchanted_Book,B::Iron_Helmet,sword,pick}){
        for(unsigned id=0;id<=15;++id)for(int rank:{1,3,5}){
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
    for(auto t:{sword,pick,B::Iron_Helmet,B::Fishing_Rod})for(int tier=1;tier<=4;++tier)
      for(unsigned seed=0;seed<1024;++seed)
        for(const auto& o:Enchanting::offers({t,1},tier,seed)){
            for(int value:{int(o.kind),o.level,o.required_level,o.xp_cost,o.lapis_cost,int(o.available)})
                std::cout.put(char(value));
        }
}
static void roundtrip(const Item_Stack& bow){
    const auto bytes=World_Transaction::item_bytes(bow);assert(bytes&&uint8_t(bytes->at(0))==104&&uint8_t(bytes->at(3))==103);
    auto actual=World_Transaction::item_state(*bytes);
    assert(actual&&Enchanting::level(*actual,flight)==1&&Enchanting::level(*actual,K::Strong_Draw)==3&&
      actual->damage==bow.damage&&actual->anvil_work==bow.anvil_work&&actual->custom_name==bow.custom_name);
    std::string invalid=*bytes;
    const auto byte=invalid.find(std::string("\x10\x01",2));
    assert(byte!=std::string::npos);invalid[byte+1]=char(2);
    assert(!World_Transaction::item_state(invalid));
    invalid=*bytes;invalid[byte]=char(31);
    assert(!World_Transaction::item_state(invalid));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)=bow;inv.swap_offhand();
    *inv.get_panel_slot_mutable(27)=bow;
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);const auto serialized=inv.serialize();
    reopen.deserialize(serialized);
    if(Enchanting::level(reopen.get_selected_stack(),flight)!=1||Enchanting::level(reopen.offhand(),flight)!=1)
        std::cerr<<"TEXT SAVE BEFORE:\n"<<serialized<<"TEXT SAVE AFTER:\n"<<reopen.serialize();
    assert(Enchanting::level(reopen.get_selected_stack(),flight)==1&&Enchanting::level(reopen.offhand(),flight)==1);
    auto binary=World_Transaction::Inventory_Codec::capture(inv);assert(binary);
    Inventory reopen2;assert(World_Transaction::Inventory_Codec::restore(reopen2,*binary));
    assert(Enchanting::level(reopen2.get_selected_stack(),flight)==1&&Enchanting::level(reopen2.offhand(),flight)==1);
    std::array<Item_Stack,Coffer_Payload::slots> stacks{};stacks.front()=bow;
    Item_Stack coffer;assert(Coffer_Payload::pack(stacks,coffer));
    auto packed=World_Transaction::item_bytes(coffer);assert(packed);
    auto restored=World_Transaction::item_state(*packed);assert(restored);
    stacks={};assert(Coffer_Payload::unpack(*restored,stacks));
    assert(Enchanting::level(stacks.front(),flight)==1&&stacks.front().custom_name==bow.custom_name);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("oc-second-flight-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    Block_Entity_Map src,dst;
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=bow;src.emplace(glm::ivec3(1,2,3),std::move(chest));
    const auto path=dir/"chest.json";
    assert(Block_Entity_Store::save(path,src)&&Block_Entity_Store::load(path,dst));
    assert(Enchanting::level(dst.begin()->second.slots[0],flight)==1&&dst.begin()->second.slots[0].custom_name==bow.custom_name);
    fs::remove_all(dir);
}
int main(int argc,char** argv){
#ifndef OC_SECOND_FLIGHT_STUB_BLOCKS
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
#endif
    if(argc==2&&std::string_view(argv[1])=="baseline"){prior();return 0;}
    auto d=Enchanting::definition(flight);
    assert(d&&unsigned(d->id)==16&&d->maximum==1&&d->table&&d->eligible==Enchanting::Eligible::Bow&&d->conflicts==K::Mending);
    assert(Enchanting::definition(K::Mending)->conflicts==flight);
    for(auto t:{B::Fishing_Rod,B::Stone,B::Arrow,B::Iron_Helmet,sword,pick})
        assert(!Enchanting::supports(flight,{t,1}));
    Item_Stack reusable{B::Bow,1,11},spark{B::Bow,1,11},flight_book{B::Book,1},spark_book{B::Book,1};
    assert(Enchanting::apply(flight_book,flight,1)&&Enchanting::apply(spark_book,K::Mending,1));
    assert(Enchanting::apply(spark,K::Mending,1)&&Enchanting::apply(reusable,flight,9));
    assert(Enchanting::level(reusable,flight)==1&&!Enchanting::apply(reusable,flight,2));
    assert(!Enchanting::supports(K::Mending,reusable)&&!Enchanting::supports(flight,spark));
    assert(Anvil::offer(reusable,spark_book).result.is_empty()&&Anvil::offer(spark,flight_book).result.is_empty());
    assert(Anvil::offer(flight_book,spark_book).result.is_empty()&&Anvil::offer(spark_book,flight_book).result.is_empty());
    auto together=reusable;together.enchant_mending=1;assert(!Enchanting::valid_registered_ranks(together));
    assert(!World_Transaction::item_bytes(together));

    for(bool quick:{false,true}){
        auto station=Block_Entity::make(Block_Entity_Type::Anvil);
        auto& left=station.slots[0];auto& right=station.slots[1];
        left=spark;right=flight_book;
        Inventory buyer;buyer.set_mode(Game_Mode::Survival);buyer.add_xp(Inventory::xp_required_for_level(20));
        Container_Session session;session.open(station);
        auto token=session.remember_anvil_display();const auto before=buyer.serialize();
        assert(!session.take_displayed_anvil_output(buyer,quick,token));
        assert(buyer.serialize()==before&&left.enchant_mending==1&&Enchanting::level(right,flight)==1);
        assert(session.close(buyer));
        left=reusable;right=spark_book;session.open(station);token=session.remember_anvil_display();
        assert(!session.take_displayed_anvil_output(buyer,quick,token));
        assert(buyer.serialize()==before&&Enchanting::level(left,flight)==1&&right.enchant_mending==1);
        assert(session.close(buyer));
        left={B::Bow,1,17};right=flight_book;session.open(station);token=session.remember_anvil_display();
        assert(session.take_displayed_anvil_output(buyer,quick,token)&&left.is_empty()&&right.is_empty());
        const auto received=quick?buyer.get_hotbar_slot(0):session.get_carried();
        assert(Enchanting::level(received,flight)==1&&received.damage==17&&received.anvil_work==1&&buyer.xp_level()==19);
        assert(!session.take_displayed_anvil_output(buyer,quick,token));
    }
    auto transfer=Anvil::offer({B::Bow,1,7},flight_book,std::string("Flight, QA"));
    assert(transfer.cost==2&&transfer.donor_count==1&&transfer.result.damage==7&&transfer.result.anvil_work==1);
    assert(Enchanting::level(transfer.result,flight)==1&&Enchanting::apply(transfer.result,K::Strong_Draw,3));
    roundtrip(transfer.result);
    Inventory payer;payer.set_mode(Game_Mode::Survival);payer.add_xp(1607);
    Item_Stack lapis{B::Lapis_Lazuli,3},bow{B::Bow,1};
    uint32_t seed=0;int slot=-1;
    for(;seed<10000&&slot<0;++seed){
        const auto offers=Enchanting::offers(bow,4,seed);
        for(int j=0;j<3;++j)if(offers[j].kind==flight&&offers[j].available&&offers[j].required_level<=payer.xp_level())slot=j;
    }
    assert(slot>=0);--seed;
    const auto offer=Enchanting::offers(bow,4,seed)[slot];
    const auto initial=payer.xp_level(),lapis_initial=lapis.count;const auto old=seed;
    assert(!Enchanting::purchase(bow,lapis,payer,4,seed,slot,old+1,offer));
    assert(payer.xp_level()==initial&&lapis.count==lapis_initial&&seed==old);
    assert(Enchanting::purchase(bow,lapis,payer,4,seed,slot,old,offer));
    assert(Enchanting::level(bow,flight)==1&&payer.xp_level()==initial-offer.xp_cost&&lapis.count==lapis_initial-offer.lapis_cost&&seed!=old);
    assert(!Enchanting::purchase(bow,lapis,payer,4,seed,slot,old,offer));
    for(unsigned s=0;s<512;++s)for(const auto& o:Enchanting::offers(spark,4,s))assert(o.kind!=flight);
    std::cout<<"PASS ID16, level cap, eligibility, mutual conflicts, actual table spend, anvil offer and text/binary/chest/coffer roundtrips.\n";
}
