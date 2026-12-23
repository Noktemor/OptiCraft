#ifndef OPTICRAFT_FADING_TRACE_H
#define OPTICRAFT_FADING_TRACE_H

#include <type_traits>
#include "world/enchanting/Enchant_Catalog.h"

namespace Fading_Trace {
    inline constexpr auto kind = Enchanting::Kind::Fading_Trace;
    static_assert(Enchanting::maximum(kind) == 1 && !Enchanting::definition(kind)->table);
    static_assert(std::is_nothrow_default_constructible_v<Item_Stack> &&
                  std::is_nothrow_move_assignable_v<Item_Stack>);

    // A book carries the inscription for an anvil; it is not cursed gear.
    // Only a real, singular, eligible item may be destroyed.
    inline bool erase_owned(Item_Stack& item) noexcept {
        if (item.count != 1 || item.is_empty() || item.type == Block_Types::Book ||
            item.type == Block_Types::Enchanted_Book || Enchanting::level(item, kind) != 1 ||
            !Enchanting::valid_registered_ranks(item)) return false;
        try {
            if (!Enchanting::eligible(item, Enchanting::Eligible::Durable)) return false;
        } catch (...) { return false; }
        item = {};
        return true;
    }
}

#endif
