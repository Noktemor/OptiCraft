#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Enchanting.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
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
    using World_Transaction::detail::put;
    using World_Transaction::item_bytes;
    using World_Transaction::item_state;
    Item_Stack blade{sword,1,17};blade.custom_name="Quiet Edge";
    blade.enchant_durability=1;blade.enchant_sharpness=3;blade.enchant_mending=1;blade.enchant_sweep=2;
    const auto encoded=item_bytes(blade);assert(encoded);
    // 1 type tag + 1 count + 4*2 rank bytes + unextended base tag. Legacy
    // embedded seven fixed ranks are absent on the new row.
    const unsigned char head[]{103,4,0,1,3,3,10,1,14,2,1};
    assert(encoded->substr(0,sizeof(head))==std::string(reinterpret_cast<const char*>(head),sizeof(head)));
    assert(encoded->size()==sizeof(head)+8+blade.custom_name.size());
    const auto restored=item_state(*encoded);
    assert(restored&&restored->damage==17&&restored->custom_name==blade.custom_name&&
           restored->enchant_mending==1&&restored->enchant_sweep==2);
    for(const auto [i,b]:{std::pair{1,0},std::pair{1,32},std::pair{2,31},
                          std::pair{3,0},std::pair{3,4},std::pair{4,0},std::pair{4,29},
                          std::pair{9,4},std::pair{10,0},std::pair{10,101},std::pair{4,14}}){
        auto bad=*encoded;bad[i]=char(b);assert(!item_state(bad));
    }
    for(std::size_t n=0;n<encoded->size();++n)assert(!item_state(encoded->substr(0,n)));
    assert(!item_state(*encoded+"x"));
    // Old exact positional row: nested Sweep -> Water -> Bow, plus Deep Breath
    // and the seven fixed ranks. The old writer is no longer needed.
    std::string previous;
    for(uint8_t b:{102,3,101,2,100,4,6})put(previous,b);
    put(previous,static_cast<uint16_t>(B::Enchanted_Book));put(previous,uint8_t{1});put(previous,uint32_t{0});
    for(uint8_t b:{1,0,0,0,0,0,0,0})put(previous,b);
    auto book=item_state(previous);
    assert(book&&book->enchant_sweep==3&&book->enchant_water_call==2&&book->enchant_bow_force==4&&book->enchant_deep_breath==2);
    assert(item_bytes(*book)->front()==char(103));
    const auto plain=item_bytes({B::Dirt,8});
    assert(plain&&plain->size()==16&&plain->front()==char(1));
    assert(item_bytes(Item_Stack{})==std::optional<std::string>(std::string(1,'\0')));

    std::array<Item_Stack,Coffer_Payload::slots> inner{};
    inner[0]=blade;inner[1]=*book;
    constexpr auto future_count=Enchanting::kind_count-Enchanting::legacy_rank_count;
    static_assert(2+future_count<=Coffer_Payload::slots);
    for(std::size_t j=0;j<future_count;++j){
        const auto id=Enchanting::legacy_rank_count+j;
        const auto k=static_cast<K>(id);
        // The registration proof is independent of the enchantment's item
        // family. Books are the standard fallback for any registered kind.
        Item_Stack item{B::Enchanted_Book,1};
        for(B type:{B::Fishing_Rod,sword,B::Iron_Helmet}){
            Item_Stack candidate{type,1};
            if(Enchanting::supports(k,candidate)){item=std::move(candidate);break;}
        }
        assert(Enchanting::apply(item,k,1));
        const auto bytes=item_bytes(item);
        assert(bytes&&uint8_t(bytes->at(2))==id);
        const auto decoded=item_state(*bytes);assert(decoded&&Enchanting::level(*decoded,k)==1);
        inner[2+j]=std::move(item);
    }
    Item_Stack coffer;assert(Coffer_Payload::pack(inner,coffer));
    auto reopened_coffer=item_state(*item_bytes(coffer));assert(reopened_coffer&&reopened_coffer->coffer);
    std::array<Item_Stack,Coffer_Payload::slots> unpacked{};
    assert(Coffer_Payload::unpack(*reopened_coffer,unpacked)&&unpacked[1].enchant_water_call==2);
    for(std::size_t j=0;j<future_count;++j)
        assert(Enchanting::level(unpacked[2+j],static_cast<K>(Enchanting::legacy_rank_count+j))==1);

    const auto root=std::filesystem::temp_directory_path()/("opticraft-enchant-ranks-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    const auto p=root/"snapshot.json";
    Block_Entity_Map source,reopen;
    auto chest=Block_Entity::make(Block_Entity_Type::Chest);
    chest.slots[0]=blade;chest.slots[1]=coffer;
    for(std::size_t j=0;j<future_count;++j)chest.slots[2+j]=inner[2+j];
    source.emplace(glm::ivec3{1,2,3},chest);
    assert(Block_Entity_Store::save(p,source)&&Block_Entity_Store::load(p,reopen));
    assert(reopen.at({1,2,3}).slots[0].enchant_sweep==2&&reopen.at({1,2,3}).slots[1].coffer);
    for(std::size_t j=0;j<future_count;++j)
        assert(Enchanting::level(reopen.at({1,2,3}).slots[2+j],static_cast<K>(Enchanting::legacy_rank_count+j))==1);
    const auto json=read(p);
    const std::string field="\"enchantments_v2\":[[0,1],[3,3],[10,1],[14,2]]";
    assert(json.find(field)!=std::string::npos&&json.find("\"sweep\":")==std::string::npos);
    const auto test_json=[&](std::string replacement){
        auto malformed=json;malformed.replace(malformed.find(field),field.size(),replacement);
        {std::ofstream out(p);out<<malformed;}
        assert(!Block_Entity_Store::load(p,reopen));
        assert(reopen.size()==1&&reopen.at({1,2,3}).slots[0].enchant_sweep==2);
    };
    for(const auto* raw:{"[]","[[14,0]]","[[14,4]]","[[31,1]]","[[14,2.5]]","[[14,\"2\"]]","[[14,1],[14,2]]",
                         "[[14,2],[0,1]]","[[14,2,0]]","[[14]]","[[true,1]]","{\"14\":2}"})
        test_json(std::string("\"enchantments_v2\":")+raw);
    test_json(field+",\"sweep\":0");
    for(const auto& [part,replacement]:{
            std::pair{std::string("\"count\":1"),std::string("\"count\":1.5")},
            std::pair{std::string("\"slot\":0"),std::string("\"slot\":999")},
            std::pair{std::string("\"damage\":17"),std::string("\"damage\":-3")},
            std::pair{std::string("\"item\":\"Item 95\""),std::string("\"item\":\"Unsupported item\"")}}){
        auto corrupted=json;const auto at=corrupted.find(part);assert(at!=std::string::npos);
        corrupted.replace(at,part.size(),replacement);
        {std::ofstream out(p);out<<corrupted;}
        assert(!Block_Entity_Store::load(p,reopen)&&reopen.at({1,2,3}).slots[0].enchant_sweep==2);
    }
    // Previous named chest field still enters the registered item state.
    auto old_json=json;old_json.replace(old_json.find(field),field.size(),"\"unbreaking\":1,\"sweep\":2");
    {std::ofstream out(p);out<<old_json;}
    assert(Block_Entity_Store::load(p,reopen)&&reopen.at({1,2,3}).slots[0].enchant_sweep==2);
    source.begin()->second.slots[0].enchant_sweep=77;
    assert(!Block_Entity_Store::save(p,source)&&read(p)==old_json);
    std::filesystem::remove_all(root);
#ifdef OPTICRAFT_CODEC_TEST_FUTURE
    std::cout<<"PASS generic registered ranks survive binary, packed coffer and e2 JSON\n";
#endif
    std::cout<<"PASS packed sorted rank storage, bounded malformed readers, old tag bridge, coffer, atomic chest JSON\n";
}
