// Direct production player, world-container and carrier readers.
// Registry adapter provides only item registration/properties; no codec is mocked.
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/logic/Hopper.h"
#include "mobs/Carrier_Save.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <string>
#include <tuple>

using B=Block_Types;
constexpr B reserved_item=static_cast<B>(1400);
constexpr B unknown_item=static_cast<B>(1401);
Block_Registry::Block_Registry(){
    m_properties.resize(1402);
    for(const auto t:{B::Cobblestone,B::Stone,B::Iron_Ingot,B::Gold_Ingot,B::Bow,
                      B::Iron_Bucket,B::Experience_Orb,reserved_item,k_signed_book,k_draft_book})
        m_properties[unsigned(t)].name="Item "+std::to_string(unsigned(t));
    m_properties[unsigned(B::Bow)].max_durability=384;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry registry;return registry;}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
Block_ID Block_Registry::get_block_id(const std::string& name)const{
    for(unsigned i=1;i<m_properties.size();++i)
        if(!m_properties[i].name.empty()&&m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID id)const{return id==static_cast<Block_ID>(reserved_item);}

static Item_Stack marked(B type,int count,std::string name){
    Item_Stack s{type,count};s.custom_name=std::move(name);return s;
}
static bool equal(const Item_Stack& a,const Item_Stack& b){
    return a.count==b.count&&Item_Stack_Transfer::same(a,b);
}
static bool same_slots(const std::vector<Item_Stack>& a,const std::vector<Item_Stack>& b){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(!equal(a[i],b[i]))return false;
    return true;
}
static std::string item_name(B b){return get_block_props(b).name;}
struct Temp {
    std::filesystem::path file=std::filesystem::temp_directory_path()/
        ("oc_named_readers_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    ~Temp(){std::error_code ec;std::filesystem::remove(file,ec);std::filesystem::remove(file.string()+".tmp",ec);}
    bool write(const std::string& data){std::ofstream o(file,std::ios::binary|std::ios::trunc);o<<data;o.close();return bool(o);}
};
static std::string carrier_fixture(B t,int count,int damage,const std::string& name,bool rest=true){
    std::ostringstream x;x<<"2 65 -1 5 27 \"\"\n"
        <<unsigned(t)<<' '<<count<<' '<<damage<<" 0 0 0 0 0 0 0 "<<std::quoted(name)<<'\n';
    if(rest)for(int i=1;i<27;++i)x<<"0 0 0 0 0 0 0 0 0 0\n";
    return x.str();
}
int main(){
    int total=0,passed=0;
    const auto check=[&](bool ok,const std::string& label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    const std::string escaped=sanitize_item_name("FILTER \"A\" \\ Б");
    const std::string trimmed=sanitize_item_name("  FILTER  ");
    check(trimmed=="FILTER"&&max_stack_for(B::Cobblestone)==64&&max_stack_for(B::Iron_Ingot)==64&&
          max_stack_for(B::Iron_Bucket)==16&&max_stack_for(B::Bow)==1,"registered item capacities and sanitizer");

    // Live player writer -> actual reader, no hand-parsed shortcut.
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    const auto cases=std::array{marked(B::Cobblestone,1,"FILTER"),marked(B::Cobblestone,4,escaped),
       marked(B::Cobblestone,64,"FILTER"),marked(B::Iron_Ingot,41,"SORT"),
       marked(B::Iron_Bucket,16,"Buckets"),marked(B::Bow,1,"Bow"),Item_Stack{B::Cobblestone,4}};
    for(size_t i=0;i<cases.size();++i){*inv.get_panel_slot_mutable(i)=cases[i];*inv.get_panel_slot_mutable(27+i)=cases[i];}
    Inventory copy; copy.set_mode(Game_Mode::Survival);copy.deserialize(inv.serialize());
    for(size_t i=0;i<cases.size();++i){
        check(equal(copy.get_panel_slot(i),cases[i]),"player storage item "+std::to_string(i));
        check(equal(copy.get_panel_slot(27+i),cases[i]),"player hotbar item "+std::to_string(i));
    }
    check(copy.serialize()==inv.serialize(),"player exact serialized roundtrip");
    Inventory legacy;legacy.deserialize("s 0 3 4\nh 0 78 41\n");
    check(equal(legacy.get_panel_slot(0),{B::Cobblestone,4})&&equal(legacy.get_hotbar_slot(0),{B::Iron_Ingot,41}),"player legacy no-name stacks unchanged");
    Inventory player_neg;
    std::ostringstream neg;
    neg<<"s 0 3 1\nname s 0 \"  FILTER  \"\n"
       <<"s 1 3 0\nname s 1 \"BAD\"\n"
       <<"s 2 3 -1\nname s 2 \"BAD\"\n"
       <<"s 3 3 65\nname s 3 \"BAD\"\n"
       <<"s 4 "<<unsigned(reserved_item)<<" 1\nname s 4 \"BAD\"\n"
       <<"s 5 "<<unsigned(unknown_item)<<" 1\nname s 5 \"BAD\"\n"
       <<"s 6 "<<unsigned(B::Experience_Orb)<<" 1\nname s 6 \"BAD\"\n"
       <<"s 7 3 4\nsd 7 1\nname s 7 \"BAD\"\n"
       <<"s 8 3 4\nname s 8 \"   \"\n"
       <<"s 9 3 4\nname s 9 \"unterminated\n"
       <<"s 10 3 4\nname s 10 \"BAD\"\nse 10 1\n"
       <<"s 11 3 65\ns 11 3 4\nname s 11 \"RECOVER\"\n"
       <<"s 12 3 4\ns 12 3 65\nname s 12 \"BAD\"\n"
       <<"s 13 3 4\nname s 13 \"BAD\"\nsd 13 1\n"
       <<"s 14 "<<unsigned(B::Iron_Bucket)<<" 17\nname s 14 \"BAD\"\n"
       <<"name s 27 \"BAD\"\nname x 0 \"BAD\"\n";
    player_neg.deserialize(neg.str());
    check(player_neg.get_panel_slot(0).custom_name=="FILTER","player sanitized legacy name");
    for(size_t i=1;i<=9;++i)check(player_neg.get_panel_slot(i).custom_name.empty(),"player rejects invalid name "+std::to_string(i));
    check(player_neg.get_panel_slot(3).count==64,"player old overstack clamp retained without name");
    check(player_neg.get_panel_slot(10).custom_name.empty(),"player late legacy rank strips name");
    check(player_neg.get_panel_slot(11).custom_name=="RECOVER"&&player_neg.get_panel_slot(11).count==4,"player valid replacement after malformed row admits label");
    check(player_neg.get_panel_slot(12).custom_name.empty()&&player_neg.get_panel_slot(12).count==64,"player oversized replacement after valid row remains unlabeled");
    check(player_neg.get_panel_slot(13).custom_name.empty()&&player_neg.get_panel_slot(13).damage==1,"player late legacy damage strips name");
    check(player_neg.get_panel_slot(14).custom_name.empty()&&player_neg.get_panel_slot(14).count==16,"player legacy bucket overstack clamps without label");


    // Real JSON store: the actual named sorter seed (41 iron, four named
    // cobblestone filler slots) and feeding chest, signed book as existing control.
    Temp temp;Block_Entity_Map src,loaded;
    const glm::ivec3 chest_at{12,80,11},hopper_at{12,79,11};
    src[chest_at]=Block_Entity::make(Block_Entity_Type::Chest);
    src[hopper_at]=Block_Entity::make(Block_Entity_Type::Hopper);
    auto& chest=src[chest_at].slots;auto& hopper=src[hopper_at].slots;
    for(size_t i=0;i<cases.size();++i)chest[i]=cases[i];
    auto book=Item_Stack{k_signed_book,1};
    const auto encoded=Player_Book::encode({"Clock note",{"One","Two"}});
    check(encoded.has_value(),"valid signed book fixture");
    if(encoded)book.book=std::make_shared<const std::string>(*encoded);
    chest[8]=book;
    hopper[0]={B::Iron_Ingot,41};
    for(size_t i=1;i<5;++i)hopper[i]=marked(B::Cobblestone,1,"FILTER");
    check(Block_Entity_Store::save(temp.file,src)&&Block_Entity_Store::load(temp.file,loaded),"actual JSON save/read");
    if(loaded.contains(chest_at)&&loaded.contains(hopper_at)){
        for(size_t i=0;i<cases.size();++i)check(equal(loaded.at(chest_at).slots[i],cases[i]),"chest item "+std::to_string(i));
        check(equal(loaded.at(chest_at).slots[8],book),"existing signed book payload intact");
        for(size_t i=0;i<5;++i)check(equal(loaded.at(hopper_at).slots[i],hopper[i]),"sorter hopper exact slot "+std::to_string(i));
        const auto plain=Item_Stack{B::Cobblestone,1};const auto& filler=loaded.at(hopper_at).slots[1];
        check(!Hopper::same(filler,plain)&&Hopper::same(filler,hopper[2]),"loaded sorter filler remains distinct from plain input");
    }else check(false,"both loaded owners exist");
    // Negative legacy JSON remains permissive about invalid rows but must
    // not attach a newly valid name to damaged, empty, unknown, reserved etc.
    std::ostringstream json;
    json<<"{\"entities\":[{\"x\":12,\"y\":80,\"z\":11,\"type\":\"chest\",\"slots\":[";
    const auto row=[&](int i,B b,int n,int d,std::string name){
        if(i)json<<',';
        json<<"{\"slot\":"<<i<<",\"item\":\""<<item_name(b)<<"\",\"count\":"<<n
            <<",\"damage\":"<<d<<",\"custom_name\":\""<<name<<"\"}";
    };
    row(0,B::Cobblestone,4,0,"  FILTER  ");row(1,B::Cobblestone,0,0,"BAD");
    row(2,B::Cobblestone,-1,0,"BAD");row(3,B::Cobblestone,65,0,"BAD");
    row(4,reserved_item,1,0,"BAD");row(5,unknown_item,1,0,"BAD");
    row(6,B::Experience_Orb,1,0,"BAD");row(7,B::Cobblestone,4,1,"BAD");
    row(8,B::Cobblestone,4,0,"   ");
    json<<"]}]}";
    Block_Entity_Map json_neg;
    check(temp.write(json.str())&&Block_Entity_Store::load(temp.file,json_neg)&&json_neg.contains(chest_at),"legacy JSON bad item rows tolerated");
    if(json_neg.contains(chest_at)){
        const auto& slots=json_neg.at(chest_at).slots;
        check(slots[0].custom_name=="FILTER","JSON sanitized legacy name");
        for(size_t i=1;i<=8;++i)check(slots[i].custom_name.empty(),"JSON rejects invalid name "+std::to_string(i));
    }

    // Real carrier codec writes every cargo slot; test semantic identity,
    // old unnamed format and malformed/truncated transactional behavior.
    Block_Entity cargo=Block_Entity::make(Block_Entity_Type::Chest);
    for(size_t i=0;i<cases.size();++i)cargo.slots[i]=cases[i];
    cargo.slots[8]=book;
    std::stringstream stream;Carrier_Save::write(stream,{2,65,-1},5.f,&cargo);
    Carrier_Save::Record rec;
    check(Carrier_Save::read(stream,rec,1402)&&same_slots(rec.cargo.slots,cargo.slots),"carrier exact all-slots actual writer/reader");
    {
        std::istringstream old("2 65 -1 5 0\n");
        Carrier_Save::Record legacy_carrier;
        check(Carrier_Save::read(old,legacy_carrier,1402)&&legacy_carrier.cargo.slots.empty(),"carrier legacy no cargo remains valid");
    }
    const auto old_bytes=[&]{std::ostringstream o;Carrier_Save::write(o,rec.position,rec.health,&rec.cargo,rec.effects,rec.custom_name);return o.str();}();
    for(const auto [type,count,damage]:{std::tuple{B::Cobblestone,0,0},std::tuple{reserved_item,1,0},
           std::tuple{unknown_item,1,0},std::tuple{B::Experience_Orb,1,0},std::tuple{B::Cobblestone,4,1}}){
        std::istringstream data(carrier_fixture(type,count,damage,"BAD"));Carrier_Save::Record t;
        const bool accepted=Carrier_Save::read(data,t,1402);
        check(!accepted||(t.cargo.slots.size()==27&&t.cargo.slots[0].custom_name.empty()),"carrier invalid name type "+std::to_string(unsigned(type))+" count "+std::to_string(count));
    }
    for(const auto& bad:{carrier_fixture(B::Cobblestone,65,0,"BAD"),carrier_fixture(B::Cobblestone,-1,0,"BAD"),
                         carrier_fixture(B::Cobblestone,1,0,"FILTER",false)}){
        std::istringstream data(bad);
        const bool accepted=Carrier_Save::read(data,rec,1402);
        std::ostringstream o;Carrier_Save::write(o,rec.position,rec.health,&rec.cargo,rec.effects,rec.custom_name);
        check(!accepted&&o.str()==old_bytes,"carrier rejected row leaves prior record unchanged");
    }
    std::cout<<"RESULT_NAMED_READERS "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
