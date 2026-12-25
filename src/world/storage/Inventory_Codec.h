#pragma once
#include "world/storage/World_Transaction.h"
#include "entities/player/Inventory.h"
#include "world/enchanting/Enchant_Catalog.h"

// Canonical resource state. UI palette/page and infinite cursor are not owned
// resources. Strict validation: never clamp or silently discard malformed data.
namespace World_Transaction {
namespace item_codec_detail {
inline std::array<int,7> enchantments(const Item_Stack& s) noexcept {
    return {s.enchant_durability,s.enchant_efficiency,s.enchant_fortune,s.enchant_sharpness,
            s.enchant_protection,s.enchant_looting,s.enchant_feather_falling};
}
inline constexpr size_t coffer_slots=27;
inline constexpr size_t max_coffer_bytes=coffer_slots*(Player_Book::max_bytes+18)+1;
static_assert(max_coffer_bytes<=UINT16_MAX);
inline bool coffer_bytes_valid(std::string_view bytes);
inline bool valid(const Item_Stack& s) {
    if(!valid_book_payload(s)||!valid_survey_ref(s)||!valid_anvil_work(s)||!valid_leather_color(s)||!Enchanting::valid_registered_ranks(s))return false;
    if(s.coffer&&(s.type!=Block_Types::Rift_Coffer||s.count!=1||!coffer_bytes_valid(*s.coffer)))return false;
    const auto e=enchantments(s);
    if(s.type==Block_Types::Air) return s.count==0&&s.damage==0&&s.custom_name.empty()&&!Enchanting::has_rank_data(s);
    const auto id=static_cast<Block_ID>(s.type);
    const auto& registry=Block_Registry::get_instance();
    if(!registry.is_known(id)||registry.is_reserved(id)||s.count<1||s.count>max_stack_for(s.type)||s.damage<0) return false;
    const int64_t base=get_block_props(s.type).max_durability;
    if(base<=0 ? s.damage!=0 : s.damage>=base+base*e[0]/2) return false;
    return s.custom_name.size()<=96&&sanitize_item_name(s.custom_name)==s.custom_name;
}
inline constexpr uint8_t bow_force_tag=100;
inline constexpr uint8_t water_call_tag=101;
inline constexpr uint8_t wide_swing_tag=102;
inline constexpr uint8_t rank_list_tag=103;
inline constexpr uint8_t anvil_work_tag=104,anvil_work_version=1;
inline constexpr uint8_t leather_color_tag=105,leather_color_version=1;
inline bool put_stack(std::string& out,const Item_Stack& s) {
    if(!valid(s)) return false;
    if(s.type==Block_Types::Air) {detail::put(out,uint8_t{0});return true;}
    const auto ranks=Enchanting::rank_rows(s);
    if(!ranks) return false;
    const uint8_t tag=s.book?11:s.survey_id?3:s.coffer?2:1;
    if(s.leather_color){detail::put(out,leather_color_tag);detail::put(out,leather_color_version);detail::put(out,s.leather_color);}
    if(s.anvil_work){
        detail::put(out,anvil_work_tag);
        detail::put(out,anvil_work_version);
        detail::put(out,s.anvil_work);
    }
    // Ranked rows are generic: count + sorted (ID, rank) bytes, followed
    // by an unextended base tag/body with no legacy fixed-rank bytes.
    if(ranks->count){
        detail::put(out,rank_list_tag);
        detail::put(out,static_cast<uint8_t>(ranks->count));
        for(std::size_t i=0;i<ranks->count;++i){
            detail::put(out,ranks->rows[i].id);
            detail::put(out,ranks->rows[i].rank);
        }
    }
    detail::put(out,static_cast<uint8_t>(tag));detail::put(out,static_cast<uint16_t>(s.type));
    detail::put(out,static_cast<uint8_t>(s.count));detail::put(out,static_cast<uint32_t>(s.damage));
    if(!ranks->count)for(int e:enchantments(s))detail::put(out,static_cast<uint8_t>(e));
    detail::put(out,static_cast<uint8_t>(s.custom_name.size()));out.append(s.custom_name);
    if(s.book){detail::put(out,static_cast<uint16_t>(s.book->size()));out.append(*s.book);}
    if(s.survey_id)detail::put(out,s.survey_id);
    if(s.coffer){detail::put(out,static_cast<uint16_t>(s.coffer->size()));out.append(*s.coffer);}
    return true;
}
inline bool get_stack(detail::Reader& r,Item_Stack& output,bool can_contain_coffer=true) {
    uint8_t tag,bow_force=0,water_call=0,sweep=0;
    if(!r.get(tag)||tag>leather_color_tag)return false;
    uint32_t color=0;
    if(tag==leather_color_tag){
        uint8_t version;
        if(!r.get(version)||version!=leather_color_version||!r.get(color)||
           color<leather_color_flag||color>leather_color_max||!r.get(tag)||!tag||tag>anvil_work_tag)return false;
    }
    uint8_t work=0;
    if(tag==anvil_work_tag){
        uint8_t version=0;
        if(!r.get(version)||version!=anvil_work_version||!r.get(work)||!work||work>max_anvil_work||
           !r.get(tag)||!tag||tag>rank_list_tag)return false;
    }
    Enchanting::Rank_List ranks{};
    if(tag==rank_list_tag){
        uint8_t count;
        if(!r.get(count)||count==0||count>Enchanting::rank_capacity)return false;
        ranks.count=count;
        for(std::size_t i=0;i<ranks.count;++i)
            if(!r.get(ranks.rows[i].id)||!r.get(ranks.rows[i].rank))return false;
        if(!r.get(tag)||(tag!=1&&tag!=2&&tag!=3&&tag!=11))return false;
    }
    // Read-only bridge for the positional tags used through Stage112.
    if(tag==wide_swing_tag){
        if(!r.get(sweep)||sweep<1||sweep>3||!r.get(tag)||tag>water_call_tag)return false;
    }
    if(tag==water_call_tag){
        if(!r.get(water_call)||water_call<1||water_call>3||!r.get(tag)||tag>bow_force_tag)return false;
    }
    if(tag==bow_force_tag){
        if(!r.get(bow_force)||bow_force<1||bow_force>5||!r.get(tag)||tag>=bow_force_tag)return false;
    }
    if((sweep||water_call||bow_force)&&(tag==0||tag==2||tag==3||tag==11))return false;
    if(!can_contain_coffer&&tag==2)return false;
    if(!tag){output=Item_Stack{};return true;}
    uint16_t id;uint8_t count,n;uint32_t damage;std::array<uint8_t,7> e{};
    if(!r.get(id)||!id||!r.get(count)||!r.get(damage)||damage>static_cast<uint32_t>(INT32_MAX)) return false;
    if(!ranks.count)for(auto& v:e)if(!r.get(v))return false;
    std::string_view name;if(!r.get(n)||n>96||!r.take(n,name))return false;
    Item_Stack s{static_cast<Block_Types>(id),count,static_cast<int>(damage),e[0],e[1],e[2],e[3],e[4],e[5],e[6],std::string(name)};
    s.enchant_bow_force=bow_force;
    s.enchant_water_call=water_call;
    s.enchant_sweep=sweep;
    if(!valid_bow_force(s)||!valid_water_call(s)||!valid_sweep(s)||(!can_contain_coffer&&s.type==Block_Types::Rift_Coffer))return false;
    if(tag==4||(tag>=8&&tag<=10))s.enchant_silk_touch=1;
    if(tag>=5&&tag<=10)s.enchant_deep_breath=tag-(tag>=8?7:4);
    if(tag>=52){
        const int bits=tag-52;s.enchant_depth_grip=1;s.enchant_mending=bits/24;s.enchant_frost_step=(bits%24)>>3;
        s.enchant_deep_breath=(bits>>1)&3;s.enchant_silk_touch=bits&1;
    }
    else if(tag>=28){const int bits=tag-28;s.enchant_mending=1;s.enchant_frost_step=bits>>3;
        s.enchant_deep_breath=(bits>>1)&3;s.enchant_silk_touch=bits&1;}
    else if(tag>=12){const int bits=tag-12;s.enchant_frost_step=1+(bits>>3);
        s.enchant_deep_breath=(bits>>1)&3;s.enchant_silk_touch=bits&1;}
    if(tag==11){uint16_t n;std::string_view b;if(!is_player_book(s.type)||!r.get(n)||n>Player_Book::max_bytes||!r.take(n,b))return false;s.book=std::make_shared<const std::string>(b);}
    if(tag==3&&(!(s.type==k_filled_survey_map)||!r.get(s.survey_id)))return false;
    if(tag==2){
        uint16_t size;std::string_view bytes;
        if(s.type!=Block_Types::Rift_Coffer||!r.get(size)||size>max_coffer_bytes||!r.take(size,bytes)||!coffer_bytes_valid(bytes))return false;
        s.coffer=std::make_shared<const std::string>(bytes);
    }
    s.anvil_work=work;s.leather_color=color;
    if(ranks.count&&!Enchanting::restore_rank_rows(s,{ranks.rows.data(),ranks.count}))return false;
    if(!valid(s))return false;
    output=std::move(s);
    return true;
}
inline bool coffer_bytes_valid(std::string_view bytes) {
    if(bytes.empty()||bytes.size()>max_coffer_bytes)return false;
    detail::Reader r{bytes};uint8_t version;
    if(!r.get(version)||version!=1)return false;
    bool nonempty=false;
    for(size_t i=0;i<coffer_slots;++i){Item_Stack s;if(!get_stack(r,s,false))return false;nonempty|=!s.is_empty();}
    return nonempty&&r.remaining.empty();
}
}
inline std::optional<std::string> item_bytes(const Item_Stack& s) noexcept {
    try{std::string out;if(!item_codec_detail::put_stack(out,s))return {};return out;}catch(...){return {};}
}
inline std::optional<Item_Stack> item_state(std::string_view bytes) noexcept {
    try{detail::Reader r{bytes};Item_Stack s;if(!item_codec_detail::get_stack(r,s)||!r.remaining.empty())return {};return s;}catch(...){return {};}
}
struct Inventory_Codec {
    static constexpr size_t legacy_slots=Inventory::k_panel_slot_count+Inventory::k_craft_size+Inventory::k_armor_count+2;
    static constexpr size_t offhand_slots=legacy_slots+1;
    static constexpr size_t slots=offhand_slots+Inventory::k_amulet_count;
    static constexpr uint64_t magic3=0x33564e49434fULL; // OCINV3: слоты амулетов после второй руки.
    static constexpr uint64_t magic2=0x32564e49434fULL;
    static constexpr uint64_t magic=0x31564e49434fULL; // wire "OCINV1\0\0"
    struct State {
        Game_Mode mode=Game_Mode::Creative;
        uint8_t selected=0;
        uint32_t xp=0;
        std::array<Item_Stack,slots> items{};
    };
    static bool valid(const State& s) {
        if((s.mode!=Game_Mode::Creative&&s.mode!=Game_Mode::Survival)||s.selected>=Inventory::k_hotbar_size||s.xp>2000000000u)return false;
        for(const auto& v:s.items)if(!item_codec_detail::valid(v))return false;
        for(size_t i=0;i<Inventory::k_armor_count;++i){const auto& v=s.items[Inventory::k_panel_slot_count+Inventory::k_craft_size+i];if(!v.is_empty()&&(v.count!=1||get_block_props(v.type).armor_slot!=static_cast<Armor_Slot>(i+1)))return false;}
        for (size_t i=offhand_slots; i<slots; ++i) {
            const auto& amulet=s.items[i];
            if (amulet.is_empty()) continue;
            if (!Inventory::is_amulet(amulet.type) || amulet.count!=1) return false;
            for (size_t j=offhand_slots; j<i; ++j)
                if (!s.items[j].is_empty() && s.items[j].type==amulet.type) return false;
        }
        return true;
    }
    static std::optional<std::string> encode(const State& s) noexcept {
        try{if(!valid(s))return {};std::string out;const bool amulets=std::any_of(s.items.begin()+offhand_slots,s.items.end(),[](const auto& item){return !item.is_empty();});const size_t encoded_slots=amulets?slots:!s.items[legacy_slots].is_empty()?offhand_slots:legacy_slots;detail::put(out,amulets?magic3:encoded_slots==offhand_slots?magic2:magic);detail::put(out,static_cast<uint8_t>(s.mode));detail::put(out,s.selected);detail::put(out,s.xp);for(size_t i=0;i<encoded_slots;++i)if(!item_codec_detail::put_stack(out,s.items[i]))return {};return out;}catch(...){return {};}
    }
    static std::optional<State> decode(std::string_view bytes) noexcept {
        try{detail::Reader r{bytes};uint64_t m;uint8_t mode;State s;if(!r.get(m)||(m!=magic&&m!=magic2&&m!=magic3)||!r.get(mode)||!r.get(s.selected)||!r.get(s.xp))return {};s.mode=static_cast<Game_Mode>(mode);for(size_t i=0;i<(m==magic3?slots:m==magic2?offhand_slots:legacy_slots);++i)if(!item_codec_detail::get_stack(r,s.items[i]))return {};if(!r.remaining.empty()||!valid(s))return {};return s;}catch(...){return {};}
    }
    static std::optional<std::string> capture(const Inventory& inv) noexcept {
        try{if(inv.m_storage.size()!=Inventory::k_panel_storage_slots||inv.m_hotbar.size()!=Inventory::k_hotbar_size||inv.m_selected_index<0||inv.m_selected_index>=static_cast<int>(Inventory::k_hotbar_size))return {};State s;s.mode=inv.m_mode;s.selected=static_cast<uint8_t>(inv.m_selected_index);s.xp=static_cast<uint32_t>(inv.m_experience);size_t i=0;
            for(const auto& v:inv.m_storage)s.items.at(i++)=v;
            for(const auto& v:inv.m_hotbar)s.items.at(i++)=v;
            for(const auto& v:inv.m_craft_grid)s.items.at(i++)=v;
            for(const auto& v:inv.m_armor)s.items.at(i++)=v;
            s.items.at(i++)=inv.m_carried_infinite?Item_Stack{}:inv.m_carried;
            s.items.at(i++)=inv.m_pending_container_return;
            s.items.at(i++)=inv.m_offhand;
            for(const auto& amulet:inv.m_amulets)s.items.at(i++)=amulet;
            return i==slots?encode(s):std::nullopt;
        }catch(...){return {};}
    }
    // All allocations and validation precede the first mutation. No palette copy.
    static bool restore(Inventory& inv,std::string_view bytes) noexcept {
        auto s=decode(bytes);if(!s||inv.m_storage.size()!=Inventory::k_panel_storage_slots||inv.m_hotbar.size()!=Inventory::k_hotbar_size)return false;
        static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
        size_t i=0;for(auto& v:inv.m_storage)v=std::move(s->items[i++]);
        for(auto& v:inv.m_hotbar)v=std::move(s->items[i++]);
        for(auto& v:inv.m_craft_grid)v=std::move(s->items[i++]);
        for(auto& v:inv.m_armor)v=std::move(s->items[i++]);
        inv.m_carried=std::move(s->items[i++]);inv.m_pending_container_return=std::move(s->items[i++]);
        inv.m_offhand=std::move(s->items[i++]);
        for(auto& amulet:inv.m_amulets)amulet=std::move(s->items[i++]);
        inv.m_carried_infinite=false;inv.m_mode=s->mode;inv.m_selected_index=s->selected;inv.m_experience=static_cast<int>(s->xp);return true;
    }
};
} // namespace World_Transaction
