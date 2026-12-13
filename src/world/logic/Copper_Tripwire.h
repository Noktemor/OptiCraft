#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace Copper_Tripwire {

// Ориентация крюка — от его опоры к нити, как у выхода медного диода.
constexpr uint8_t facing_mask=3u, attached_bit=16u, powered_bit=32u;
constexpr unsigned max_string_cells=40, sample_period=10;
enum class Kind : uint8_t { Other, Hook, Line };
struct Cell { Kind kind; uint8_t meta; };
enum class Match : uint8_t { Broken, Unloaded, Attached };
struct Link {
    Match state;
    glm::ivec3 far;
    unsigned string_cells;
};

inline constexpr glm::ivec3 direction(uint8_t meta) {
    switch(meta&facing_mask){
        case 1:return {1,0,0};
        case 2:return {0,0,1};
        case 3:return {-1,0,0};
        default:return {0,0,-1};
    }
}

// Узнаёт пару без загрузки новых чанков. Неизвестный участок отличается
// от фактического разрыва и не публикует ложный фронт при выгрузке.
template<class Read>
Link find(glm::ivec3 start,uint8_t meta,const Read& read) {
    const auto step=direction(meta);
    const auto reverse=uint8_t(((meta&facing_mask)+2u)&facing_mask);
    auto p=start;
    for(unsigned distance=1;distance<=max_string_cells+1;++distance){
        p+=step;
        const auto cell=read(p);
        if(!cell)return {Match::Unloaded,{},0};
        if(cell->kind==Kind::Hook){
            if(distance>1&&(cell->meta&facing_mask)==reverse)
                return {Match::Attached,p,distance-1};
            return {Match::Broken,{},0};
        }
        if(cell->kind!=Kind::Line)break;
    }
    return {Match::Broken,{},0};
}

inline constexpr glm::ivec3 at(glm::ivec3 origin,glm::ivec3 step,int distance){
    return {origin.x+distance*step.x,origin.y+distance*step.y,origin.z+distance*step.z};
}

inline constexpr uint8_t hook_state(uint8_t meta,bool attached,bool powered) {
    return uint8_t((meta&~(attached_bit|powered_bit))|
        (attached?attached_bit:0u)|(attached&&powered?powered_bit:0u));
}

} // namespace Copper_Tripwire
