#pragma once
#include "entities/player/Item_Stack_Transfer.h"

// Готовый результат обработки — новый предмет без пользовательских метаданных.
namespace Processing_Output {
inline bool fits(const Item_Stack& slot, Block_Types type, int count) {
    if (type == Block_Types::Air || count <= 0) return false;
    const int limit = max_stack_for(type);
    if (count > limit) return false;
    if (slot.is_empty()) return true;
    return Item_Stack_Transfer::same(slot, Item_Stack{type, count}) && slot.count <= limit - count;
}
// После fits, на единственном владельце симуляции: только небросающие изменения.
inline void publish(Item_Stack& slot, Block_Types type, int count) noexcept {
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    if (slot.is_empty()) slot = Item_Stack{type, count};
    else slot.count += count;
}
inline void consume_one(Item_Stack& slot) noexcept {
    if (--slot.count <= 0) slot = {};
}
}
