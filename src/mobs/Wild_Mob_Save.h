#pragma once
#include "mobs/Mob_Name_Tag.h"
#include "mobs/Animal_Lead.h"
#include "entities/animals/Breeding.h"
#include "entities/animals/Equine_Kind.h"
#include "entities/animals/Sheep_Fleece.h"
#include "mobs/Mob_Equipment.h"
#include "world/storage/Inventory_Codec.h"
#include "mobs/Pet_Rules.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <deque>
#include <cstdlib>
#include <cstring>
#include <locale>
#include <string_view>
#include <type_traits>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// Sleeping records have no model, physics agent, or AI. Time is frozen while asleep.
namespace Wild_Mob_Save {
inline constexpr const char* magic="OC_WILD_10";
inline constexpr const char* v13_magic="OC_WILD_13";
inline constexpr const char* v12_magic="OC_WILD_12";
inline constexpr const char* v11_magic="OC_WILD_11";
inline constexpr const char* v9_magic="OC_WILD_9";
inline constexpr const char* v8_magic="OC_WILD_8";
inline constexpr const char* v7_magic="OC_WILD_7";
inline constexpr const char* v6_magic="OC_WILD_6";
inline constexpr const char* v5_magic="OC_WILD_5";
inline constexpr const char* v4_magic="OC_WILD_4";
inline constexpr const char* previous_magic="OC_WILD_3";
inline constexpr const char* old_magic="OC_WILD_2";
inline constexpr const char* older_magic="OC_WILD_1";
enum class Group : unsigned { Pig, Passive, Horse, Hostile, Fauna, PendingSplit };
enum class Pig_Saddle : uint8_t { None, Worn, Pending_Drop };
inline constexpr unsigned skeleton_kind_id=1; // stable Hostile_Kind::Skeleton ID
inline constexpr unsigned spider_kind_id=2; // stable Hostile_Kind::Spider ID
inline constexpr unsigned slime_kind_id=6; // stable Hostile_Kind::Slime ID
inline constexpr unsigned retired_guard_kind=13; // deliberately never admitted (experimental mob)
inline constexpr unsigned heathwatch_weaver_kind_id=14;
inline constexpr unsigned stone_borer_kind_id=15;
inline constexpr unsigned dune_worn_kind_id=16;
inline constexpr unsigned rime_archer_kind_id=17;
inline constexpr unsigned mine_spinner_kind_id=18;
inline constexpr unsigned bird_rider_kind_id=19;
inline constexpr unsigned chicken_kind_id=2; // Passive_Kind::Chicken
inline constexpr unsigned storm_rider_kind_id=20;
inline constexpr unsigned storm_omen_kind_id=21; // Dedicated state, never a wild row.
inline constexpr unsigned hostile_kind_count=22; // end of enum, including reserved slot 13
inline constexpr bool valid_hostile_kind(unsigned kind) noexcept {
    return kind<retired_guard_kind||kind==heathwatch_weaver_kind_id||kind==stone_borer_kind_id||kind==dune_worn_kind_id||kind==rime_archer_kind_id||kind==mine_spinner_kind_id||kind==bird_rider_kind_id||kind==storm_rider_kind_id;
}
inline constexpr unsigned fauna_kind_count=15; // stable fauna enum IDs, appended rather than renumbered
struct Record {
    Group group=Group::Pig;
    unsigned kind=0,tier=0;
    glm::vec3 position{};
    float hp=0,yaw=0;
    Breeding_State breeding{};
    Pets::State pet{};
    bool trusted=false;
    uint8_t skeleton_rest=0; // 1 seated, 2 lying; in-progress wakes resume upright
    bool wool=true;
    uint8_t fleece_color=0;
    float wool_timer=0,egg_timer=360;
    unsigned last_food=0,parent_a=0,parent_b=0;
    std::array<unsigned, static_cast<std::size_t>(Mob_Equipment_Slot::Count)> equip{};
    uint8_t recoverable_armor=0;
    std::string equipment_extra; // Present only when armor has non-default item state.
    std::string effects;
    std::string custom_name;
    Animal_Lead::State leash;
    Pig_Saddle pig_saddle=Pig_Saddle::None; // One plain item; no runtime rider identity.
    uint64_t compound_id=0; // Session-independent wild Spider/Skeleton association.
};
inline constexpr std::size_t armor_begin=std::size_t(Mob_Equipment_Slot::Helmet);
inline constexpr std::size_t equip_count=std::size_t(Mob_Equipment_Slot::Count);
// A v2 ranked armor row has 11 base bytes, plus optional 3-byte anvil wrapper, rank pairs and name;
// ordinary old unranked armor is within the same conservative bound.
inline constexpr std::size_t extra_limit=(equip_count-armor_begin)*(14+2*Enchanting::rank_capacity+96);
inline void capture_equipment(Record& r,const Mob_Equipment& gear) {
    std::string extra;
    bool special=false;
    for(std::size_t i=0;i<r.equip.size();++i){
        const auto& item=gear.slots[i];
        r.equip[i]=item.is_empty()?0:unsigned(item.type);
        if(i>=armor_begin&&!item.is_empty())
            special|=item.damage!=0||!item.custom_name.empty()||
                Enchanting::has_rank_data(item)||item.anvil_work;
    }
    if(special)for(std::size_t i=armor_begin;i<r.equip.size();++i)
        if(!World_Transaction::item_codec_detail::put_stack(extra,gear.slots[i]))
            throw std::runtime_error("Invalid mob armor");
    r.equipment_extra=std::move(extra);
    r.recoverable_armor=gear.recoverable_armor;
}
inline bool decode_extra(const Record& r,std::array<Item_Stack,equip_count-armor_begin>& items) {
    if(r.group!=Group::Hostile||r.equipment_extra.empty()||r.equipment_extra.size()>extra_limit)return false;
    World_Transaction::detail::Reader reader{r.equipment_extra};
    for(std::size_t j=0;j<items.size();++j){
        auto& item=items[j];
        if(!World_Transaction::item_codec_detail::get_stack(reader,item,false)||unsigned(item.type)!=r.equip[armor_begin+j])return false;
        if(!item.is_empty()&&(item.count!=1||item.survey_id||
              get_block_props(item.type).armor_slot!=Armor_Slot(j+1)))return false;
    }
    return reader.remaining.empty();
}
inline bool restore_equipment(const Record& r,Mob_Equipment& gear) {
    Mob_Equipment loaded{};
    std::array<Item_Stack,equip_count-armor_begin> items;
    if(!r.equipment_extra.empty()&&!decode_extra(r,items))return false;
    for(std::size_t i=0;i<r.equip.size();++i)if(r.equip[i])
        loaded.slots[i]=i>=armor_begin&&!r.equipment_extra.empty()
            ?std::move(items[i-armor_begin]):Item_Stack{Block_Types(r.equip[i]),1};
    loaded.recoverable_armor=r.recoverable_armor;
    gear=std::move(loaded);
    return true;
}
inline bool valid_equipment(const Record& r) {
    for(std::size_t i=armor_begin;i<equip_count;++i)if(r.recoverable_armor&(1u<<(i-armor_begin))){
        const auto id=static_cast<Block_ID>(r.equip[i]);
        const auto& registry=Block_Registry::get_instance();
        if(r.equip[i]>=k_max_block_types||!registry.is_known(id)||registry.is_reserved(id)||
           registry.get_properties(id).armor_slot!=Armor_Slot(i-armor_begin+1))return false;
    }
    if(r.equipment_extra.empty())return true;
    std::array<Item_Stack,equip_count-armor_begin> items;
    return decode_extra(r,items);
}
inline bool pending_pig_saddle(const Record& r) noexcept {
    return r.group==Group::Pig&&r.pig_saddle==Pig_Saddle::Pending_Drop;
}
enum class Compound_Family : unsigned {None,Web,Bird};
inline constexpr Compound_Family compound_family(const Record& r) noexcept {
    if(r.group==Group::Hostile){
        if(r.kind==spider_kind_id||r.kind==skeleton_kind_id)return Compound_Family::Web;
        if(r.kind==bird_rider_kind_id)return Compound_Family::Bird;
    }
    if(r.group==Group::Passive&&r.kind==chicken_kind_id)return Compound_Family::Bird;
    return Compound_Family::None;
}
inline constexpr unsigned compound_role(const Record& r) noexcept {
    switch(compound_family(r)){
        case Compound_Family::Web:return r.kind==spider_kind_id?1:2;
        case Compound_Family::Bird:return r.group==Group::Passive?1:2;
        default:return 0;
    }
}
inline bool valid_compound(const Record& r) noexcept {
    return !r.compound_id||(compound_family(r)!=Compound_Family::None&&!r.skeleton_rest&&
         !(r.group==Group::Passive&&r.breeding.is_baby()));
}
inline bool valid(const Record& r) {
    if(!valid_compound(r))return false;
    if(r.pig_saddle!=Pig_Saddle::None){
        if(r.group!=Group::Pig||r.breeding.is_baby())return false;
        switch(r.pig_saddle){
            case Pig_Saddle::Worn:if(!(r.hp>0))return false;break;
            case Pig_Saddle::Pending_Drop:if(r.hp!=0)return false;break;
            default:return false;
        }
    }
    if(!Animal_Lead::valid(r.leash)||(r.leash&&r.group!=Group::Pig&&r.group!=Group::Passive))return false;
    const auto p=r.position;
    for(float v:{p.x,p.y,p.z,r.hp,r.yaw,r.breeding.grow_left,r.breeding.love_left,r.breeding.cooldown_left,r.wool_timer,r.egg_timer})if(!std::isfinite(v))return false;
    if(std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y||(r.group==Group::PendingSplit||pending_pig_saddle(r)?r.hp!=0:r.hp<=0)||r.hp>10000||r.effects.size()>4096||!Mob_Name_Tag::valid_name(r.custom_name)||(r.group==Group::PendingSplit&&!r.custom_name.empty()))return false;
    if(r.breeding.grow_left<0||r.breeding.grow_left>Config::animal_baby_grow_seconds||r.breeding.love_left<0||r.breeding.love_left>Config::animal_love_seconds||r.breeding.cooldown_left<0||r.breeding.cooldown_left>Config::animal_breed_cooldown_seconds)return false;
    if(r.pet.tamed||r.pet.sitting||r.pet.love>Pets::love_ticks||r.pet.cooldown>Pets::cooldown_ticks||r.pet.baby>Pets::grow_ticks||r.wool_timer<0||r.wool_timer>86400||r.egg_timer<0||r.egg_timer>86400||r.last_food>65535||r.parent_a>65535||r.parent_b>65535)return false;
    if(r.trusted&&(r.group!=Group::Fauna||r.kind!=12))return false;
    if(r.fleece_color>=Sheep_Fleece::count||(r.fleece_color&&(r.group!=Group::Passive||r.kind!=1)))return false;
    if(r.skeleton_rest>2||(r.skeleton_rest&&(r.group!=Group::Hostile||r.kind!=skeleton_kind_id)))return false;
    for(const auto id:r.equip) if(id>=k_max_block_types) return false;
    if(r.recoverable_armor){
        if(r.group!=Group::Hostile||r.kind>1||r.recoverable_armor>15)return false;
        for(std::size_t i=armor_begin;i<equip_count;++i)
            if((r.recoverable_armor&(1u<<(i-armor_begin)))&&r.equip[i]==0)return false;
    }
    if(r.equipment_extra.size()>extra_limit||(!r.equipment_extra.empty()&&r.group!=Group::Hostile))return false;
    switch(r.group){case Group::Pig:return r.kind==0;case Group::Horse:return Equine::valid(r.kind)&&(r.kind!=unsigned(Equine::Kind::Mule)||(r.breeding.love_left==0.f&&r.breeding.cooldown_left==0.f));case Group::Passive:return r.kind<3;case Group::Hostile:return valid_hostile_kind(r.kind)&&r.tier<=2;case Group::Fauna:return r.kind<fauna_kind_count;case Group::PendingSplit:return r.kind==slime_kind_id&&r.tier>=1&&r.tier<=2;default:return false;}
}
inline Record pending_split(glm::vec3 position,unsigned tier){
    Record r;r.group=Group::PendingSplit;r.kind=slime_kind_id;r.tier=tier;r.position=position;return r;
}
inline bool hostile_record(const Record& r){return r.group==Group::Hostile||r.group==Group::PendingSplit;}
namespace Row_Detail {
// The typical wild mob has no custom inventory payload or long effect list.
// Format an entire row into a bounded stack buffer; oversized or nonstandard
// stream requests keep the previous formatting path unchanged.
class Row {
    std::array<char,1024> bytes_;
    size_t at_=0;
    bool ok_=true;
public:
    void put(char c)noexcept{
        if(at_>=bytes_.size()){ok_=false;return;}
        bytes_[at_++]=c;
    }
    template<class T> void number(T v)noexcept{
        if(!ok_||at_>=bytes_.size()){ok_=false;return;}
        char* first=bytes_.data()+at_;char* last=bytes_.data()+bytes_.size();
        std::to_chars_result result{};
        if constexpr(std::is_floating_point_v<T>){
            if(!std::isfinite(v)){ok_=false;return;}
            result=std::to_chars(first,last,double(v),std::chars_format::general,9);
        }else if constexpr(std::is_same_v<T,bool>)result=std::to_chars(first,last,unsigned(v));
        else result=std::to_chars(first,last,v);
        if(result.ec!=std::errc{}||result.ptr<first||result.ptr>last)ok_=false;
        else at_=size_t(result.ptr-bytes_.data());
    }
    template<class... T> void numbers(T... v)noexcept{
        ((put(' '),number(v)),...);
    }
    void quoted(std::string_view value)noexcept{
        put('"');
        for(char c:value){if(c=='"'||c=='\\')put('\\');put(c);if(!ok_)break;}
        put('"');
    }
    bool write(std::ostream& out)const{
        if(!ok_)return false;
        out.precision(9);
        out.write(bytes_.data(),std::streamsize(at_));
        return true; // a failed stream remains failed; never append a second row
    }
};
}
inline bool standard_row_stream(std::ostream& o){
    const auto flags=o.flags();
    return !(!o.good()||o.tie()||o.width()!=0||o.getloc()!=std::locale::classic()||
       (flags&std::ios_base::basefield)!=std::ios_base::dec||
       (flags&std::ios_base::floatfield)!=std::ios_base::fmtflags(0)||
       (flags&(std::ios_base::boolalpha|std::ios_base::showbase|std::ios_base::showpoint|std::ios_base::showpos|
               std::ios_base::uppercase|std::ios_base::unitbuf))!=std::ios_base::fmtflags(0));
}
inline bool write_fast_row(std::ostream& o,const Record& r,int format_version){
    if(!standard_row_stream(o))return false;
    Row_Detail::Row row;
    row.number(unsigned(r.group));
    row.numbers(r.kind,r.tier,r.position.x,r.position.y,r.position.z,r.hp,r.yaw,r.breeding.grow_left,
        r.breeding.love_left,r.breeding.cooldown_left,r.pet.love,r.pet.cooldown,r.pet.baby,r.wool,r.wool_timer,
        r.egg_timer,r.last_food,r.parent_a,r.parent_b);
    row.put(' ');row.quoted(r.effects);row.numbers(r.trusted);
    for(const auto id:r.equip)row.numbers(id);
    row.numbers(unsigned(r.leash.mode),r.leash.paid,r.leash.anchor.x,r.leash.anchor.y,r.leash.anchor.z,
        unsigned(r.recoverable_armor));
    row.put(' ');
    if(r.equipment_extra.empty())row.put('-');
    else{
        constexpr char hex[]="0123456789abcdef";
        for(unsigned char c:r.equipment_extra){row.put(hex[c>>4]);row.put(hex[c&15]);}
    }
    row.numbers(unsigned(r.skeleton_rest));
    if(format_version>=10)row.numbers(unsigned(r.fleece_color));
    if(format_version>=11)row.numbers(unsigned(r.pig_saddle));
    if(format_version>=12)row.numbers(r.compound_id);
    if(!r.custom_name.empty()){row.put(' ');row.quoted(r.custom_name);}
    row.put('\n');
    return row.write(o);
}
inline void write_legacy_row(std::ostream& o,const Record& r,int format_version){
    o<<unsigned(r.group)<<' '<<r.kind<<' '<<r.tier<<' '<<std::setprecision(9)<<r.position.x<<' '<<r.position.y<<' '<<r.position.z<<' '<<r.hp<<' '<<r.yaw<<' '<<r.breeding.grow_left<<' '<<r.breeding.love_left<<' '<<r.breeding.cooldown_left<<' '<<r.pet.love<<' '<<r.pet.cooldown<<' '<<r.pet.baby<<' '<<r.wool<<' '<<r.wool_timer<<' '<<r.egg_timer<<' '<<r.last_food<<' '<<r.parent_a<<' '<<r.parent_b<<' '<<std::quoted(r.effects)<<' '<<r.trusted;
    for(const auto id:r.equip) o<<' '<<id;
    o<<' '<<unsigned(r.leash.mode)<<' '<<r.leash.paid<<' '<<r.leash.anchor.x<<' '<<r.leash.anchor.y<<' '<<r.leash.anchor.z;
    o<<' '<<unsigned(r.recoverable_armor)<<' ';
    if(r.equipment_extra.empty())o<<'-';
    else {
        constexpr char hex[]="0123456789abcdef";
        for(unsigned char c:r.equipment_extra)o<<hex[c>>4]<<hex[c&15];
    }
    o<<' '<<unsigned(r.skeleton_rest);
    if(format_version>=10)o<<' '<<unsigned(r.fleece_color);
    if(format_version>=11)o<<' '<<unsigned(r.pig_saddle);
    if(format_version>=12){
        char digits[20]; // UINT64_MAX has exactly twenty decimal digits.
        const auto end=std::to_chars(digits,digits+sizeof(digits),r.compound_id).ptr;
        o.put(' ');o.write(digits,end-digits);
    }
    Mob_Name_Tag::write_suffix(o,r.custom_name);o<<'\n';
}
inline void write(std::ostream& o,const Record& r,int format_version=10){
    if((r.compound_id&&(format_version<12||(format_version<13&&compound_family(r)==Compound_Family::Bird)))||!valid_compound(r)){o.setstate(std::ios::failbit);return;}
    // Never silently serialize a stored saddle to an older version.
    if(format_version<11&&r.pig_saddle!=Pig_Saddle::None){o.setstate(std::ios::failbit);return;}
    static const bool fastRows=[]{
        const char* v=std::getenv("OPTICRAFT_AUTOSAVE_WILD_FAST_ROWS");return !v||v[0]!='0';
    }();
    if(fastRows&&write_fast_row(o,r,format_version))return;
    write_legacy_row(o,r,format_version);
}
inline bool read(std::istream& in,Record& dest,int format_version=10){Record r;unsigned g,w;
    if(format_version<1||format_version>13)return false;
    if(!(in>>g>>r.kind>>r.tier>>r.position.x>>r.position.y>>r.position.z>>r.hp>>r.yaw>>r.breeding.grow_left>>r.breeding.love_left>>r.breeding.cooldown_left>>r.pet.love>>r.pet.cooldown>>r.pet.baby>>w>>r.wool_timer>>r.egg_timer>>r.last_food>>r.parent_a>>r.parent_b>>std::quoted(r.effects))||g>unsigned(format_version>=4?Group::PendingSplit:Group::Fauna)||w>1)return false;
    r.group=Group(g);r.wool=w!=0;
    if(format_version>=2){unsigned trusted=0;if(!(in>>trusted)||trusted>1)return false;r.trusted=trusted!=0;}
    if(format_version>=3) for(auto& id:r.equip) if(!(in>>id)) return false;
    if(format_version>=6){
        unsigned mode=0,paid=0;
        if(!(in>>mode>>paid>>r.leash.anchor.x>>r.leash.anchor.y>>r.leash.anchor.z)||
           mode>unsigned(Animal_Lead::Mode::Fence)||paid>1)return false;
        r.leash.mode=Animal_Lead::Mode(mode);r.leash.paid=paid!=0;
    }
    if(format_version>=8){
        unsigned mask;
        if(!(in>>mask)||mask>15)return false;
        r.recoverable_armor=uint8_t(mask);
    }
    if(format_version>=7){
        std::string extra;if(!(in>>extra))return false;
        if(extra!="-"){
            if(extra.empty()||extra.size()%2||extra.size()>2*extra_limit)return false;
            const auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
            for(std::size_t i=0;i<extra.size();i+=2){
                const int hi=nibble(extra[i]),lo=nibble(extra[i+1]);
                if(hi<0||lo<0)return false;
                r.equipment_extra.push_back(char((hi<<4)|lo));
            }
        }
    }
    if(format_version>=9){
        unsigned posture=0;
        if(!(in>>posture)||posture>2)return false;
        r.skeleton_rest=uint8_t(posture);
    }
    if(format_version>=10){
        unsigned color=0;
        if(!(in>>color)||color>=Sheep_Fleece::count)return false;
        r.fleece_color=uint8_t(color);
    }
    if(format_version>=11){
        std::string saddle;
        if(!(in>>saddle)||saddle.size()!=1||saddle[0]<'0'||saddle[0]>'2')return false;
        r.pig_saddle=static_cast<Pig_Saddle>(saddle[0]-'0');
    }
    if(format_version>=12){
        std::string token;
        if(!(in>>token)||token.empty()||token.size()>20||(token.size()>1&&token.front()=='0'))return false;
        const auto result=std::from_chars(token.data(),token.data()+token.size(),r.compound_id);
        if(result.ec!=std::errc{}||result.ptr!=token.data()+token.size())return false;
    }
    if(format_version>=5){ if(!Mob_Name_Tag::read_suffix(in,r.custom_name))return false; }
    else { in>>std::ws;if(!in.eof())return false; }
    if(!valid(r)||(format_version<13&&r.compound_id&&compound_family(r)==Compound_Family::Bird))return false;dest=std::move(r);return true;
}
using Key=std::pair<int,int>;
inline constexpr int region_size=64;
inline Key key(glm::vec3 p){return {int(std::floor(p.x/region_size)),int(std::floor(p.z/region_size))};}
// A sleeping region is immutable until its owning Store changes the deque.
// Cache only rows that are independent of live mount/rider state.
namespace Row_Detail {
inline constexpr size_t region_row_limit=64*1024,region_cache_limit=512*1024,region_cache_entries=256;
class Region_Buffer final:public std::streambuf {
public:
    std::string bytes;
protected:
    std::streamsize xsputn(const char* p,std::streamsize n)override{
        if(n<0||size_t(n)>region_row_limit-bytes.size())return 0;
        bytes.append(p,size_t(n));return n;
    }
    int_type overflow(int_type c)override{
        if(traits_type::eq_int_type(c,traits_type::eof()))return traits_type::not_eof(c);
        if(bytes.size()==region_row_limit)return traits_type::eof();
        bytes.push_back(traits_type::to_char_type(c));return c;
    }
};
struct Region_Cache {
    struct Blob {int version;std::string bytes;};
    std::map<Key,Blob> rows;
    size_t capacity=0;
    Region_Cache()=default;
    // Copies need only the authoritative records. Never duplicate cache memory.
    Region_Cache(const Region_Cache&)noexcept{}
    Region_Cache& operator=(const Region_Cache&)noexcept{clear();return *this;}
    Region_Cache(Region_Cache&& other)noexcept:rows(std::move(other.rows)),capacity(other.capacity){other.clear();}
    Region_Cache& operator=(Region_Cache&& other)noexcept{
        if(this!=&other){rows=std::move(other.rows);capacity=other.capacity;other.clear();}return *this;
    }
    void invalidate(const Key& k)noexcept{
        const auto it=rows.find(k);
        if(it!=rows.end()){capacity-=it->second.bytes.capacity();rows.erase(it);}
    }
    void clear()noexcept{rows.clear();capacity=0;}
};
}
class Store {
    mutable Row_Detail::Region_Cache m_cache;
    std::map<Key,std::deque<Record>> m_regions;
    size_t m_cursor=0;
    std::array<size_t,3> m_compound_count{};
public:
    void clear(){m_cache.clear();m_regions.clear();m_cursor=0;m_compound_count.fill(0);}
    void add(Record r){
        if(!valid(r))return;
        const auto family=r.compound_id?compound_family(r):Compound_Family::None;
        const auto k=key(r.position);m_cache.invalidate(k);
        m_regions[k].push_back(std::move(r));
        if(family!=Compound_Family::None)++m_compound_count[unsigned(family)];
    }
    bool add_compound_pair(Record spider,Record skeleton){
        const auto family=compound_family(spider);
        if(family==Compound_Family::None||compound_family(skeleton)!=family||
           compound_role(spider)!=1||compound_role(skeleton)!=2||
           !spider.compound_id||spider.compound_id!=skeleton.compound_id||
           !valid(spider)||!valid(skeleton)||
           has_compound_role(family,spider.compound_id,spider.kind)||
           has_compound_role(family,spider.compound_id,skeleton.kind))return false;
        const auto a=key(spider.position),b=key(skeleton.position);
        m_cache.invalidate(a);m_cache.invalidate(b);
        auto first=m_regions.end();bool pushed=false;
        try{
            first=m_regions.try_emplace(a).first;
            first->second.push_back(std::move(spider));pushed=true;
            m_regions.try_emplace(b).first->second.push_back(std::move(skeleton));
        }catch(...){
            if(pushed)first->second.pop_back();
            for(const auto k:{a,b}){
                const auto found=m_regions.find(k);
                if(found!=m_regions.end()&&found->second.empty())m_regions.erase(found);
            }
            return false;
        }
        m_compound_count[unsigned(family)]+=2;return true;
    }
    size_t count() const {size_t n=0;for(const auto& [k,q]:m_regions)n+=q.size();return n;}
    template<class Fn> void each(Fn&& f)const{for(const auto& [k,q]:m_regions)for(const auto& r:q)f(r);}
    // Read-only bounded scan around a spawn event. A true predicate stops
    // traversal before any unrelated sleeping regions are touched.
    template<class Pred> bool any_nearby(glm::vec3 center,float radius,Pred&& pred)const{
        const auto lo=key(center-glm::vec3(radius,0,radius)),hi=key(center+glm::vec3(radius,0,radius));
        for(int x=lo.first;x<=hi.first;++x)for(int z=lo.second;z<=hi.second;++z){
            const auto it=m_regions.find({x,z});
            if(it==m_regions.end())continue;
            for(const auto& r:it->second)if(pred(r))return true;
        }
        return false;
    }
    template<class Pred> void remove_if(Pred&& f){for(auto i=m_regions.begin();i!=m_regions.end();){std::erase_if(i->second,[&](const Record& r){
            if(!f(r))return false;
            m_cache.invalidate(i->first);
            if(r.compound_id)--m_compound_count[unsigned(compound_family(r))];return true;
        });if(i->second.empty())i=m_regions.erase(i);else ++i;}}
    // Only probe nearby region keys; failed candidates rotate so one blocked mob cannot starve others.
    template<class Fn> unsigned wake(glm::vec3 center,float radius,unsigned budget,Fn&& f){
        auto lo=key(center-glm::vec3(radius,0,radius)),hi=key(center+glm::vec3(radius,0,radius));
        const size_t width=size_t(hi.first-lo.first+1),height=size_t(hi.second-lo.second+1),total=width*height;
        if(!total||!budget)return 0;
        unsigned attempted=0;size_t visited=0;
        const size_t start=m_cursor%total;
        for(;visited<total&&attempted<budget;++visited){const size_t slot=(start+visited)%total;auto i=m_regions.find({lo.first+int(slot%width),lo.second+int(slot/width)});if(i==m_regions.end())continue;
            auto& q=i->second;m_cache.invalidate(i->first);const auto n=std::min<size_t>(q.size(),std::min<unsigned>(4,budget-attempted));
            for(size_t j=0;j<n;++j){++attempted;
                // Keep ownership until the callback commits. If the callback or
                // deque growth throws, the original front record is retained.
                if(!q.front().compound_id&&f(q.front()))q.pop_front();
                else {q.push_back(std::move(q.front()));q.pop_front();}}
            if(q.empty())m_regions.erase(i);
        }
        m_cursor=(start+std::max<size_t>(1,visited))%total;return attempted;
    }
    bool has_colored_fleece()const{
        for(const auto& [key,q]:m_regions)
            if(std::ranges::any_of(q,[](const Record& r){return r.fleece_color!=0;}))return true;
        return false;
    }
    bool has_pig_saddle()const{
        for(const auto& [key,q]:m_regions)
            if(std::ranges::any_of(q,[](const Record& r){return r.pig_saddle!=Pig_Saddle::None;}))return true;
        return false;
    }
    // Stable regions are admitted once, until invalidated. On a large traversed
    // world, retaining an already-admitted subset avoids full sequential LRU
    // thrash. The cache is optional; everything else uses the ordinary writer.
    template<class Keep> void save_sleeping(std::ostream& out,int version,Keep&& keep,bool use_cache=true)const{
        static const bool enabled=[]{
            const char* v=std::getenv("OPTICRAFT_AUTOSAVE_WILD_REGION_CACHE");return !v||v[0]!='0';
        }();
        for(const auto& [k,q]:m_regions){
            if(q.empty())continue;
            if(use_cache&&enabled&&standard_row_stream(out)){
                auto found=m_cache.rows.find(k);
                if(found!=m_cache.rows.end()&&found->second.version!=version){
                    m_cache.invalidate(k);found=m_cache.rows.end();
                }
                if(found!=m_cache.rows.end()){
                    out.precision(9);out.write(found->second.bytes.data(),std::streamsize(found->second.bytes.size()));
                    continue;
                }
                if(m_cache.rows.size()<Row_Detail::region_cache_entries&&
                   m_cache.capacity<Row_Detail::region_cache_limit&&
                   std::ranges::none_of(q,[](const Record& r){return r.compound_id!=0;})){
                    // Preparation is speculative and may fail without changing
                    // either the authoritative records or the destination.
                    try{
                        Row_Detail::Region_Buffer buf;
                        std::ostream temp(&buf);temp.imbue(std::locale::classic());
                        for(const auto& r:q){write(temp,r,version);if(!temp)break;}
                        if(temp&&buf.bytes.capacity()<=Row_Detail::region_cache_limit-m_cache.capacity){
                            found=m_cache.rows.try_emplace(k,Row_Detail::Region_Cache::Blob{version,std::move(buf.bytes)}).first;
                            m_cache.capacity+=found->second.bytes.capacity();
                        }
                    }catch(const std::bad_alloc&){}
                    if(found!=m_cache.rows.end()){
                        out.precision(9);out.write(found->second.bytes.data(),std::streamsize(found->second.bytes.size()));
                        continue;
                    }
                }
            }
            for(const auto& r:q){
                if(r.compound_id&&!keep(r)){auto survivor=r;survivor.compound_id=0;write(out,survivor,version);}
                else write(out,r,version);
            }
        }
    }
    size_t cached_region_count()const noexcept{return m_cache.rows.size();}
    size_t cached_region_capacity()const noexcept{return m_cache.capacity;}
    void save(std::ostream& out,int version=10)const{save_sleeping(out,version,[](const Record&){return true;});}
    // The only caller has a bounded local wake radius. Search only its
    // resident-candidate footprint, then erase both records by association.
    template<class F> bool wake_compound(glm::vec3 center,float radius,F&& f){
        return wake_compound(Compound_Family::Web,center,radius,std::forward<F>(f));
    }
    template<class F> bool wake_compound(Compound_Family family,glm::vec3 center,float radius,F&& f){
        if(!has_compounds(family)||!(radius>=0.f&&radius<=128.f)||
           !std::isfinite(center.x)||!std::isfinite(center.y)||!std::isfinite(center.z)||
           std::abs(center.x)>1.e7f||std::abs(center.z)>1.e7f)return false;
        uint64_t committed=0;
        const auto nearby=[&](const Record& r){
            const auto d=r.position-center;
            return d.x*d.x+d.z*d.z<=radius*radius&&std::abs(d.y)<=96.f;
        };
        any_nearby(center,radius,[&](const Record& spider){
            if(!spider.compound_id||compound_family(spider)!=family||compound_role(spider)!=1||!nearby(spider))return false;
            return any_nearby(center,radius,[&](const Record& rider){
                if(rider.compound_id!=spider.compound_id||compound_family(rider)!=family||compound_role(rider)!=2||
                   !nearby(rider)||!f(spider,rider))return false;
                committed=spider.compound_id;return true;
            });
        });
        if(!committed)return false;
        remove_if([&](const Record& r){return r.compound_id==committed&&compound_family(r)==family;});
        return true;
    }
    void unlink_compound(uint64_t id) noexcept {unlink_compound(Compound_Family::Web,id);}
    void unlink_compound(Compound_Family family,uint64_t id) noexcept {
        if(!id||!has_compounds(family))return;
        for(auto& [key,q]:m_regions)for(auto& r:q)
            if(r.compound_id==id&&compound_family(r)==family){m_cache.invalidate(key);r.compound_id=0;--m_compound_count[unsigned(family)];}
    }
    bool has_compound_role(uint64_t id,unsigned kind)const noexcept {return has_compound_role(Compound_Family::Web,id,kind);}
    bool has_compound_role(Compound_Family family,uint64_t id,unsigned kind)const noexcept {
        if(!has_compounds(family)||!id)return false;
        for(const auto& [key,q]:m_regions)
            if(std::ranges::any_of(q,[&](const Record& r){return r.compound_id==id&&r.kind==kind&&compound_family(r)==family;}))return true;
        return false;
    }
    void clear_compounds(Compound_Family family) noexcept {
        if(!has_compounds(family))return;
        for(auto& [key,q]:m_regions)for(auto& r:q)
            if(r.compound_id&&compound_family(r)==family){m_cache.invalidate(key);r.compound_id=0;}
        m_compound_count[unsigned(family)]=0;
    }
    void clear_compounds() noexcept {
        if(!has_compounds())return;
        for(auto& [key,q]:m_regions)for(auto& r:q)if(r.compound_id){m_cache.invalidate(key);r.compound_id=0;}
        m_compound_count.fill(0);
    }
    bool has_compounds(Compound_Family family)const noexcept {
        const auto i=unsigned(family);return i!=0&&i<m_compound_count.size()&&m_compound_count[i]!=0;
    }
    bool has_compounds()const noexcept {return has_compounds(Compound_Family::Web)||has_compounds(Compound_Family::Bird);}
    void load(std::istream& in,bool (*admit)(const Record&)=nullptr){
        std::string line;
        if(!std::getline(in,line)||(line!=v13_magic&&line!=v12_magic&&line!=v11_magic&&line!=magic&&line!=v9_magic&&line!=v8_magic&&line!=v7_magic&&line!=v6_magic&&line!=v5_magic&&line!=v4_magic&&line!=previous_magic&&line!=old_magic&&line!=older_magic))return;
        const int format_version=line==v13_magic?13:line==v12_magic?12:line==v11_magic?11:line==magic?10:line==v9_magic?9:line==v8_magic?8:line==v7_magic?7:line==v6_magic?6:line==v5_magic?5:line==v4_magic?4:line==previous_magic?3:line==old_magic?2:1;
        clear();
        // One admitted record per role is retained. When a valid duplicate role
        // poisons the association, no retained record for that ID may bind.
        std::map<std::pair<Compound_Family,uint64_t>,unsigned> roles;
        constexpr unsigned ambiguous=4;
        while(std::getline(in,line)){
            if(line.size()>8192)continue;
            std::istringstream row(line);Record r;
            if(!read(row,r,format_version)||(admit&&!admit(r)))continue;
            if(r.compound_id){
                unsigned& bits=roles[{compound_family(r),r.compound_id}];
                const unsigned role=compound_role(r);
                if(bits&role){bits|=ambiguous;continue;}
                bits|=role;
            }
            add(std::move(r));
        }
        if(!roles.empty())for(auto& [key,q]:m_regions)for(auto& r:q)
            if(r.compound_id&&roles.find({compound_family(r),r.compound_id})->second!=3){r.compound_id=0;--m_compound_count[unsigned(compound_family(r))];}
    }
};
}
