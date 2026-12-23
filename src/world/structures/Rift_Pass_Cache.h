#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/books/Player_Book.h"
#include <memory>
namespace Rift_Pass_Cache {
inline void fill(Block_Entity& chest){
    if(chest.type!=Block_Entity_Type::Chest||chest.slots.size()!=Block_Entity_Slots::chest)return;
    for(const auto& slot:chest.slots)if(!slot.is_empty())return;
    static const auto note=[]{
        const auto bytes=Player_Book::encode({"Перевальный журнал",{
            "Двойной тёплый огонь\nведёт назад.\nХолодный отмечает тайник.\nНе сходи с настила.",
            "Follow the twin warm lights\nback to the first shore.\nThe cool light marks this\nsupply cache.\nKeep to the deck."
        }});
        return bytes?std::make_shared<const std::string>(*bytes):std::shared_ptr<const std::string>{};
    }();
    if(note){
        chest.slots[4]={k_signed_book,1};
        chest.slots[4].book=note;
    }
    chest.slots[13]={Block_Types::Wind_Capsule,2};
    chest.slots[22]={Block_Types::Glow_Shard,3};
}
}
