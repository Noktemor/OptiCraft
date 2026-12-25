#pragma once

#include "world/enchanting/Enchant_Catalog.h"
#include <algorithm>
#include <type_traits>
#include <utility>
#include <vector>

namespace Item_Stack_Transfer {
// Совпадение всех данных предмета, а не только ID и прочности.
inline bool same(const Item_Stack& a, const Item_Stack& b) noexcept {
    return a.type == b.type && same_book_payload(a,b) && a.survey_id == b.survey_id && a.damage == b.damage && a.anvil_work == b.anvil_work && a.leather_color == b.leather_color && a.custom_name == b.custom_name &&
        Enchanting::same_ranks(a,b) &&
        (a.coffer==b.coffer||(a.coffer&&b.coffer&&*a.coffer==*b.coffer));
}

inline Item_Stack& target(Item_Stack& s) noexcept { return s; }
inline Item_Stack& target(Item_Stack* s) noexcept { return *s; }

// Копирование скалярных полей не выделяет память. Имя готовится отдельно.
inline Item_Stack unnamed(const Item_Stack& s, int count) noexcept {
    Item_Stack out{s.type,count,s.damage};
    out.coffer=s.coffer;out.survey_id=s.survey_id;out.book=s.book;out.anvil_work=s.anvil_work;out.leather_color=s.leather_color;
    Enchanting::copy_rank_data(out,s);
    return out;
}

// Collect into the existing cursor. All payloads are already owned and match;
// only counts change. Partial stacks precede full stacks, no output or virtual
// slots are passed by the caller. Sources must be unique.
template<class Range>
int collect_matching(Range&& sources,Item_Stack& cursor) noexcept {
    if(cursor.is_empty())return 0;
    const int limit=max_stack_for(cursor.type);
    const int initial=cursor.count;
    for(bool full:{false,true})for(auto&& entry:sources){
        auto& s=target(entry);
        if(cursor.count>=limit)return cursor.count-initial;
        if(&s==&cursor||s.is_empty()||(s.count>=limit)!=full||!same(s,cursor))continue;
        const int n=std::min(limit-cursor.count,s.count);
        cursor.count+=n;s.count-=n;
        if(s.count==0)s={};
    }
    return cursor.count-initial;
}

// At most 64 physical targets can receive a finite stack. Both personal
// inventory and container UI use this kernel, including their previews.
struct Distribution {
    std::array<size_t,64> indices{};
    std::array<int,64> amounts{};
    size_t count=0;
    int total=0;
    int at(size_t i) const noexcept {
        for(size_t n=0;n<count;++n)if(indices[n]==i)return amounts[n];
        return 0;
    }
};
inline bool can_distribute(const Item_Stack& cursor,const Item_Stack* slot) noexcept {
    return slot&&slot!=&cursor&&!cursor.is_empty()&&
        (slot->is_empty()||(slot->count<max_stack_for(cursor.type)&&same(*slot,cursor)));
}
template<class Read>
Distribution plan_distribution(std::span<const size_t> order,const Item_Stack& cursor,bool right,Read&& read) noexcept{
    Distribution p;
    if(cursor.is_empty())return p;
    std::array<const Item_Stack*,64> seen{};
    for(auto i:order){
        const auto* s=read(i);
        if(!can_distribute(cursor,s)||std::find(seen.begin(),seen.begin()+p.count,s)!=seen.begin()+p.count)continue;
        seen[p.count]=s;p.indices[p.count++]=i;
        if(p.count>=seen.size()||p.count>=size_t(cursor.count))break;
    }
    if(!p.count)return p;
    const int per=right?1:cursor.count/int(p.count),limit=max_stack_for(cursor.type);
    for(size_t n=0;n<p.count;++n){
        const auto& s=*seen[n];const int cap=limit-(s.is_empty()?0:s.count);
        p.amounts[n]=std::max(0,std::min({per,cap,cursor.count-p.total}));
        p.total+=p.amounts[n];
    }
    return p;
}
template<class Write>
int commit_distribution(const Distribution& p,Item_Stack& cursor,Write&& write){
    if(!p.total)return 0;
    std::array<Item_Stack,64> prepared{};
    std::array<Item_Stack*,64> targets{};
    try{
        for(size_t n=0;n<p.count;++n)if(p.amounts[n]){
            auto* s=write(p.indices[n]);if(!can_distribute(cursor,s))return 0;
            targets[n]=s;
            if(s->is_empty()){prepared[n]=cursor;prepared[n].count=p.amounts[n];}
        }
    }catch(const std::bad_alloc&){return 0;}
    for(size_t n=0;n<p.count;++n)if(auto* s=targets[n]){
        if(s->is_empty())*s=std::move(prepared[n]);else s->count+=p.amounts[n];
    }
    cursor.count-=p.total;if(cursor.count==0)cursor={};
    return p.total;
}

// targets: уникальные слоты в порядке приоритета, без nullptr.
// При исключении до фиксации ни один слот не меняется. Для обычных предметов
// с пустым именем нет динамических выделений. При exact частичная выдача запрещена.
template<class Range>
int insert(Range&& targets, const Item_Stack& source, bool exact = false) {
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    if (source.is_empty()||!valid_survey_ref(source)||!valid_book_payload(source)||!valid_anvil_work(source)||!valid_leather_color(source)||!Enchanting::valid_attachment_ranks(source)) return 0;
    const int limit = max_stack_for(source.type);
    if (limit <= 0) return 0;
    int remaining = source.count;
    for (auto&& entry : targets) {
        const auto& s = target(entry);
        if (&s != &source && !s.is_empty() && same(s, source) && s.count < limit)
            remaining -= std::min(remaining, limit - s.count);
        if (!remaining) break;
    }
    size_t empty_slots = 0;
    if (remaining) for (auto&& entry : targets) {
        const auto& s = target(entry);
        if (&s != &source && s.is_empty()) {
            ++empty_slots;
            remaining -= std::min(remaining, limit);
        }
        if (!remaining) break;
    }
    const int accepted = source.count - remaining;
    if (!accepted || (exact && remaining)) return 0;

    // Любое потенциально бросающее копирование имени происходит до первого изменения.
    std::vector<std::string> names;
    if (!source.custom_name.empty() && empty_slots)
        names.assign(empty_slots, source.custom_name);

    remaining = accepted;
    for (auto&& entry : targets) {
        auto& s = target(entry);
        if (&s != &source && !s.is_empty() && same(s, source) && s.count < limit) {
            const int n = std::min(remaining, limit - s.count);
            s.count += n;
            remaining -= n;
        }
        if (!remaining) return accepted;
    }
    size_t name_index = 0;
    for (auto&& entry : targets) {
        auto& s = target(entry);
        if (&s != &source && s.is_empty()) {
            const int n = std::min(remaining, limit);
            auto prepared = unnamed(source, n);
            if (!names.empty()) prepared.custom_name = std::move(names[name_index++]);
            s = std::move(prepared);
            remaining -= n;
        }
        if (!remaining) break;
    }
    return accepted;
}
}
