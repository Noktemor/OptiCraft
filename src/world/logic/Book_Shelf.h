#pragma once
#include "world/blocks/Block_Entity.h"
#include <cmath>
namespace Book_Shelf {
inline bool accepts(const Item_Stack& s){
    return !s.is_empty()&&(s.type==Block_Types::Book||s.type==Block_Types::Enchanted_Book||
                           is_player_book(s.type))&&valid_book_payload(s);
}
// Four textured sides expose the same six slots. Horizontal coordinates
// increase from left to right for the player facing the selected side.
inline int slot(glm::ivec3 face,glm::vec3 local){
    if(face.y||std::abs(face.x)+std::abs(face.z)!=1)return -1;
    const float u=face.z>0?local.x:face.z<0?1-local.x:face.x>0?1-local.z:local.z;
    if(!std::isfinite(u)||!std::isfinite(local.y))return -1;
    return (local.y>=.5f?0:3)+(u<6.f/16?0:u<11.f/16?1:2);
}
constexpr int signal(uint8_t meta){return (meta&7u)<7?(meta&7u):0;}
constexpr uint8_t changed(uint8_t old,unsigned index){
    return uint8_t(((old^8u)&8u)|(index+1u));
}
inline unsigned occupied(const Block_Entity& e){
    unsigned mask=0;
    for(unsigned i=0;i<6&&i<e.slots.size();++i)if(!e.slots[i].is_empty())mask|=1u<<i;
    return mask;
}
}
