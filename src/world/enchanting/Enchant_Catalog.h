#pragma once
#include "entities/player/Inventory.h"
#include "world/enchanting/Bow_Force.h"
#include "world/enchanting/Water_Call.h"
#include "world/enchanting/Tide_Tread.h"
#include "world/enchanting/Armor_Wards.h"
#include "entities/effects/Melee_Ember.h"
#include "world/enchanting/Bristle_Ward.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Enchanting {
// Default for new mechanics: generic slot, identical rank style in both
// views, no legacy validation hook, append to the tooltip in ID order.
#define OC_NEW_ENCHANT(kind,id,max,eligible,table,conflict,name,key,style) \
    OC_ENCHANT(kind,id,nullptr,max,eligible,nullptr,table,conflict,name,key,"",style,style,id)
#define OC_NEW_MELEE_SPECIALTY(kind,id,name,key) \
    OC_ENCHANT_FAMILY(kind,id,nullptr,5,Melee,nullptr,true,Invalid,name,key,"",Bow,Bow,id,Melee_Damage)
#define OC_NEW_ARMOR_WARD(kind,id,name,key) \
    OC_ENCHANT_FAMILY(kind,id,nullptr,Armor_Wards::max_rank,Ward_Armor,nullptr,true,Invalid,name,key,"",Roman_IV,Roman_IV,id,Armor_Protection)

enum class Kind : uint8_t {
#define OC_ENCHANT(kind,id,...) kind=id,
#define OC_ENCHANT_FAMILY(kind,id,...) kind=id,
#include "world/enchanting/Enchant_Definitions.inc"
#undef OC_ENCHANT_FAMILY
#undef OC_ENCHANT
    Invalid=255
};

enum class Eligible : uint8_t { Durable, Mining, Melee, Armor, Feet, Silk, Head, Bow, Rod, Sword, Ward_Armor };
enum class Exclusion_Group : uint8_t { None, Armor_Protection, Melee_Damage };
enum class Legacy_Check : uint8_t { None, Silk, Breath, Frost, Mending, Depth, Bow, Water, Sweep };
constexpr Legacy_Check legacy_check_id(std::nullptr_t) noexcept {return Legacy_Check::None;}
constexpr Legacy_Check legacy_check_id(Legacy_Check id) noexcept {return id;}
enum class Number_Style : uint8_t { Decimal, Fixed_I, Breath, Frost, Omit, Bow, Water, Three, Roman_IV };
struct Definition {
    Kind id;
    int Item_Stack::*legacy;
    int maximum;
    Eligible eligible;
    Legacy_Check legacy_check;
    bool table;
    Kind conflicts;
    Exclusion_Group exclusion;
    const char* name;
    std::string_view key, hud_short;
    Number_Style table_number, hud_number;
    uint8_t hud_order;
};
inline constexpr auto catalog=std::array{
#define OC_ENCHANT_FAMILY(kind,id,member,max,eligible,check,table,conflict,name,key,short_label,table_num,hud_num,order,family) \
    Definition{Kind::kind,member,max,Eligible::eligible,legacy_check_id(check),table,Kind::conflict,Exclusion_Group::family,name,key,short_label,Number_Style::table_num,Number_Style::hud_num,order},
#define OC_ENCHANT(kind,id,member,max,eligible,check,table,conflict,name,key,short_label,table_num,hud_num,order) \
    OC_ENCHANT_FAMILY(kind,id,member,max,eligible,check,table,conflict,name,key,short_label,table_num,hud_num,order,None)
#include "world/enchanting/Enchant_Definitions.inc"
#undef OC_ENCHANT
#undef OC_ENCHANT_FAMILY
};
#undef OC_NEW_ARMOR_WARD
#undef OC_NEW_MELEE_SPECIALTY
#undef OC_NEW_ENCHANT
inline constexpr std::size_t legacy_rank_count=15;
inline constexpr std::size_t rank_capacity=legacy_rank_count+k_future_enchant_slots;
inline constexpr unsigned kind_count=static_cast<unsigned>(catalog.size());
static_assert(rank_capacity<255);
constexpr const Definition* definition(Kind k) noexcept {
    const auto i=static_cast<unsigned>(k);
    return i<catalog.size()?&catalog[i]:nullptr;
}
consteval bool valid_catalog_definition() {
    if(catalog.size()<legacy_rank_count||catalog.size()>rank_capacity)return false;
    for(std::size_t i=0;i<catalog.size();++i){
        const auto& d=catalog[i];
        if(static_cast<std::size_t>(d.id)!=i||d.maximum<1||d.maximum>255||!*d.name||
           (d.legacy!=nullptr)!=(i<legacy_rank_count)||d.hud_order>=catalog.size())return false;
        if(!d.legacy&&(d.legacy_check!=Legacy_Check::None||d.key.empty()))return false;
        if(d.exclusion==Exclusion_Group::Armor_Protection&&d.eligible!=Eligible::Armor&&d.eligible!=Eligible::Ward_Armor)return false;
        if(d.exclusion==Exclusion_Group::Melee_Damage&&d.eligible!=Eligible::Melee)return false;
        if(d.conflicts!=Kind::Invalid){
            const auto conflict_id=static_cast<std::size_t>(d.conflicts);
            if(conflict_id>=catalog.size()||conflict_id==i||catalog[conflict_id].conflicts!=d.id)return false;
        }
        for(std::size_t j=0;j<i;++j)
            if((d.legacy&&d.legacy==catalog[j].legacy)||d.hud_order==catalog[j].hud_order||
               (!d.key.empty()&&d.key==catalog[j].key))return false;
    }
    return true;
}
static_assert(valid_catalog_definition(),"Enchant IDs/indexes/order must stay dense and unique; new IDs use generic slots");
inline constexpr auto hud_order=[]{
    std::array<Kind,kind_count> out{};
    for(const auto& d:catalog)out[d.hud_order]=d.id;
    return out;
}();

constexpr int read_rank(const Item_Stack& s,const Definition& d) noexcept {
    return d.legacy ? s.*(d.legacy) : s.future_enchants[static_cast<unsigned>(d.id)-legacy_rank_count];
}
inline void set_rank_unchecked(Item_Stack& s,const Definition& d,int rank) noexcept {
    if(d.legacy)s.*(d.legacy)=rank;
    else s.future_enchants[static_cast<unsigned>(d.id)-legacy_rank_count]=static_cast<uint8_t>(rank);
}
constexpr int level(const Item_Stack& s,Kind k) noexcept {
    const auto i=static_cast<std::size_t>(k);
    return i<catalog.size()?read_rank(s,catalog[i]):0;
}
constexpr int maximum(Kind k) noexcept {
    const auto i=static_cast<std::size_t>(k);
    return i<catalog.size()?catalog[i].maximum:5; // historical fallback for invalid callers
}
constexpr const char* name(Kind k) noexcept {
    const auto i=static_cast<std::size_t>(k);
    return i<catalog.size()?catalog[i].name:"?";
}
constexpr bool conflicts(Kind k,const Item_Stack& item) noexcept {
    const auto i=static_cast<std::size_t>(k);
    if(i>=catalog.size())return false;
    const auto& definition=catalog[i];
    const auto other=definition.conflicts;
    if(other!=Kind::Invalid&&level(item,other)>0)return true;
    if(definition.exclusion!=Exclusion_Group::None)for(const auto& d:catalog)
        if(d.id!=k&&d.exclusion==definition.exclusion&&read_rank(item,d)>0)return true;
    return false;
}
inline bool eligible(const Item_Stack& item,Eligible rule) {
    const auto& p=get_block_props(item.type);
    if(p.max_durability<=0)return false;
    switch(rule){
        case Eligible::Durable:return true;
        case Eligible::Mining:return silk_mining_tool(p.tool_type)||p.tool_type==Tool_Type::Hoe;
        case Eligible::Melee:return p.tool_type==Tool_Type::Sword||p.tool_type==Tool_Type::Weapon;
        case Eligible::Armor:return p.armor_slot!=Armor_Slot::None;
        case Eligible::Ward_Armor:return p.armor_slot!=Armor_Slot::None&&p.armor_points>0;
        case Eligible::Feet:return p.armor_slot==Armor_Slot::Feet;
        case Eligible::Silk:return silk_mining_tool(p.tool_type);
        case Eligible::Head:return p.armor_slot==Armor_Slot::Head;
        case Eligible::Bow:return item.type==Block_Types::Bow;
        case Eligible::Rod:return item.type==Block_Types::Fishing_Rod;
        case Eligible::Sword:return wide_swing_sword(item);
    }
    return false;
}
inline bool valid_future_ranks(const Item_Stack& s) {
    for(const auto& d:catalog){
        if(!d.legacy&&read_rank(s,d)!=0&&
           (read_rank(s,d)>d.maximum||s.damage<0||s.count!=1||s.coffer||s.book||s.survey_id||
            conflicts(d.id,s)||(s.type!=Block_Types::Enchanted_Book&&!eligible(s,d.eligible))))return false;
    }
    for(std::size_t i=kind_count-legacy_rank_count;i<s.future_enchants.size();++i)
        if(s.future_enchants[i])return false; // unknown future IDs aren't silently discarded
    return true;
}
inline bool validate_legacy_attachment(Legacy_Check check,const Item_Stack& s) {
    switch(check){
        case Legacy_Check::None:return true;
        case Legacy_Check::Silk:return valid_silk_touch(s);
        case Legacy_Check::Breath:return valid_deep_breath(s);
        case Legacy_Check::Frost:return valid_frost_step(s);
        case Legacy_Check::Mending:return valid_mending(s);
        case Legacy_Check::Depth:return valid_depth_grip(s);
        case Legacy_Check::Bow:return valid_bow_force(s);
        case Legacy_Check::Water:return valid_water_call(s);
        case Legacy_Check::Sweep:return valid_sweep(s);
    }
    return false;
}
inline bool valid_attachment_ranks(const Item_Stack& s) {
    for(const auto& d:catalog)if(!validate_legacy_attachment(d.legacy_check,s))return false;
    return valid_future_ranks(s);
}
constexpr bool ranks_in_bounds(const Item_Stack& s) noexcept {
    for(const auto& d:catalog){const int l=read_rank(s,d);if(l<0||l>d.maximum)return false;}
    return true;
}
inline bool valid_registered_ranks(const Item_Stack& s) noexcept {
    try{return ranks_in_bounds(s)&&valid_attachment_ranks(s);}catch(...){return false;}
}
inline bool supports(Kind kind,const Item_Stack& item) {
    const auto* d=definition(kind);
    if(item.is_empty()||item.count!=1||!d||!valid_attachment_ranks(item)||conflicts(kind,item))return false;
    return item.type==Block_Types::Book||item.type==Block_Types::Enchanted_Book||eligible(item,d->eligible);
}
inline void commit_level(Item_Stack& item,Kind kind,int lvl) noexcept {
    if(conflicts(kind,item))return;
    if(item.type==Block_Types::Book)item.type=Block_Types::Enchanted_Book;
    if(const auto* d=definition(kind))set_rank_unchecked(item,*d,lvl);
}
constexpr bool has_rank_data(const Item_Stack& s) noexcept {
    for(const auto& d:catalog)if(read_rank(s,d))return true;
    return std::any_of(s.future_enchants.begin(),s.future_enchants.end(),[](uint8_t r){return r!=0;});
}
constexpr bool same_ranks(const Item_Stack& a,const Item_Stack& b) noexcept {
    for(const auto& d:catalog)if(d.legacy&&read_rank(a,d)!=read_rank(b,d))return false;
    return a.future_enchants==b.future_enchants;
}
inline void copy_rank_data(Item_Stack& out,const Item_Stack& from) noexcept {
    for(const auto& d:catalog)if(d.legacy)out.*(d.legacy)=from.*(d.legacy);
    out.future_enchants=from.future_enchants;
}
constexpr int64_t hud_rank_total(const Item_Stack& s) noexcept {
    int64_t count=0;for(const auto& d:catalog)count+=read_rank(s,d);
    return count;
}
inline constexpr const char* wide_swing_roman(int rank) noexcept {return rank==3?"III":rank==2?"II":"I";}
inline std::string rank_caption(Number_Style style,int rank) {
    switch(style){
        case Number_Style::Decimal:return std::to_string(rank);
        case Number_Style::Fixed_I:return "I";
        case Number_Style::Breath:return std::string(std::clamp(rank,1,3),'I');
        case Number_Style::Frost:return rank==1?"I":"II";
        case Number_Style::Omit:return {};
        case Number_Style::Bow:return Bow_Force::roman(rank);
        case Number_Style::Water:return Water_Call::roman(rank);
        case Number_Style::Three:return wide_swing_roman(rank);
        case Number_Style::Roman_IV:return rank==4?"IV":wide_swing_roman(rank);
    }
    return {};
}

struct Rank_Row {uint8_t id,rank;};
struct Rank_List {std::array<Rank_Row,rank_capacity> rows{};std::size_t count=0;};
inline std::optional<Rank_List> rank_rows(const Item_Stack& s) noexcept {
    if(!valid_registered_ranks(s))return {};
    Rank_List out;
    for(const auto& d:catalog)if(const int rank=read_rank(s,d);rank)
        out.rows[out.count++]={static_cast<uint8_t>(d.id),static_cast<uint8_t>(rank)};
    return out;
}
// Used by explicit v2 formats. The old item fields and ranks are not mutated
// on a rejected row. Callers validate type, name and enclosing record too.
inline bool restore_rank_rows(Item_Stack& s,std::span<const Rank_Row> rows) noexcept {
    if(s.is_empty()||has_rank_data(s)||rows.empty()||rows.size()>catalog.size())return false;
    try{
        Item_Stack candidate=s;
        int previous=-1;
        for(const auto r:rows){
            const auto* d=definition(static_cast<Kind>(r.id));
            if(int(r.id)<=previous||!d||r.rank<1||r.rank>d->maximum)return false;
            set_rank_unchecked(candidate,*d,r.rank);
            previous=r.id;
        }
        if(!valid_registered_ranks(candidate)||!valid_book_payload(candidate))return false;
        copy_rank_data(s,candidate);
        return true;
    }catch(...){return false;}
}
}
