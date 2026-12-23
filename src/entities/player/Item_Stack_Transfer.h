#pragma once

#include "world/enchanting/Enchant_Catalog.h"
#include <algorithm>
#include <type_traits>
#include <utility>
#include <vector>

namespace Item_Stack_Transfer {
// Совпадение всех данных предмета, а не только ID и прочности.
inline bool same(const Item_Stack& a, const Item_Stack& b) noexcept {
    return a.type == b.type && same_book_payload(a,b) && a.survey_id == b.survey_id && a.damage == b.damage && a.anvil_work == b.anvil_work && a.custom_name == b.custom_name &&
        Enchanting::same_ranks(a,b) &&
        (a.coffer==b.coffer||(a.coffer&&b.coffer&&*a.coffer==*b.coffer));
}

inline Item_Stack& target(Item_Stack& s) noexcept { return s; }
inline Item_Stack& target(Item_Stack* s) noexcept { return *s; }

// Копирование скалярных полей не выделяет память. Имя готовится отдельно.
inline Item_Stack unnamed(const Item_Stack& s, int count) noexcept {
    Item_Stack out{s.type,count,s.damage};
    out.coffer=s.coffer;out.survey_id=s.survey_id;out.book=s.book;out.anvil_work=s.anvil_work;
    Enchanting::copy_rank_data(out,s);
    return out;
}

// targets: уникальные слоты в порядке приоритета, без nullptr.
// При исключении до фиксации ни один слот не меняется. Для обычных предметов
// с пустым именем нет динамических выделений. При exact частичная выдача запрещена.
template<class Range>
int insert(Range&& targets, const Item_Stack& source, bool exact = false) {
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    if (source.is_empty()||!valid_survey_ref(source)||!valid_book_payload(source)||!valid_anvil_work(source)||!Enchanting::valid_attachment_ranks(source)) return 0;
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
