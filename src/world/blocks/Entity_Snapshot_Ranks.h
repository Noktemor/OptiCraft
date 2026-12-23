#pragma once
#include "world/enchanting/Enchant_Catalog.h"
#include <array>
#include <utility>

namespace Block_Entity_Store_Detail {
// Every catalog legacy member is selected at compile time. OR preserves any
// nonzero value (including invalid negative ranks); every generic slot is
// checked, including unknown future IDs. Only the all-zero case bypasses the
// catalog walks, whose bounds and attachment checks are vacuously true.
template<size_t... I>
constexpr bool zero_legacy(const Item_Stack& s,std::index_sequence<I...>)noexcept{
    static_assert(((Enchanting::catalog[I].legacy!=nullptr)&&...));
    return (0 | ... | (s.*Enchanting::catalog[I].legacy))==0;
}
inline constexpr bool zero_rank_words(const Item_Stack& s)noexcept{
    return zero_legacy(s,std::make_index_sequence<Enchanting::legacy_rank_count>{})&&
        s.future_enchants==std::array<uint8_t,k_future_enchant_slots>{};
}
inline std::optional<Enchanting::Rank_List> snapshot_ranks(const Item_Stack& s,bool shortcut=true)noexcept{
    if(shortcut&&zero_rank_words(s))return Enchanting::Rank_List{};
    return Enchanting::rank_rows(s);
}
}
