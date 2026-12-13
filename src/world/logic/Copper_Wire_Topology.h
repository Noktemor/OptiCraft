#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <cstdlib>

// Общая электрическая топология медных проводов. Никаких списков смежности в чанках:
// соединение определяется локальными блоками, поэтому одинаково работает после загрузки.
namespace Copper_Wire_Topology {
inline constexpr uint8_t dot_bit=0x40u;
inline constexpr uint8_t floor_arms(uint8_t actual,uint8_t meta){
    if(!actual)return (meta&dot_bit)?0u:15u;
    if((actual&5u)==0u)return 10u;
    if((actual&10u)==0u)return 5u;
    return actual;
}
inline bool full_conductor(Block_Types type) {
    const auto& props = get_block_props(type);
    return props.is_solid && props.is_opaque && props.shape == Block_Shape::None;
}

template<class Type>
bool connected(glm::ivec3 a, uint8_t am, glm::ivec3 b, uint8_t bm, const Type& type) {
    am &= 7u; bm &= 7u;
    const glm::ivec3 d = b - a;
    const int horizontal = std::abs(d.x) + std::abs(d.z);
    if (am == bm) {
        if (am == 0u) {
            if (d.y == 0) return horizontal == 1;
            if (std::abs(d.y) != 1 || horizontal != 1) return false;
            const glm::ivec3 low = d.y < 0 ? b : a;
            const glm::ivec3 high = d.y < 0 ? a : b;
            // Провода на ступени соединяются по боковой грани полного блока.
            // Полный блок прямо над нижним проводом перекрывает подъём.
            return full_conductor(type(high - glm::ivec3(0,1,0))) &&
                   !full_conductor(type(low + glm::ivec3(0,1,0)));
        }
        if (am == 1u || am == 2u) return d.x == 0 && std::abs(d.y) + std::abs(d.z) == 1;
        if (am == 3u || am == 4u) return d.z == 0 && std::abs(d.y) + std::abs(d.x) == 1;
        return false;
    }
    const glm::ivec3 wall = am == 0u ? b : a;
    const glm::ivec3 floor = am == 0u ? a : b;
    const uint8_t mount = am == 0u ? bm : am;
    const glm::ivec3 shift = mount == 1u ? glm::ivec3(1,0,0) :
        mount == 2u ? glm::ivec3(-1,0,0) :
        mount == 3u ? glm::ivec3(0,0,1) :
        mount == 4u ? glm::ivec3(0,0,-1) : glm::ivec3(0,0,0);
    return mount >= 1u && mount <= 4u && wall - floor == shift;
}

// Порядок N,E,S,W совпадает с битами ответвлений геометрии.
inline constexpr glm::ivec3 cardinal[4] = {
    {0,0,-1}, {1,0,0}, {0,0,1}, {-1,0,0}
};
}
