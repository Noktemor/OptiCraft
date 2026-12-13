#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdint>
namespace Copper_Automation {
inline bool actuator(Block_Types t){return t==Block_Types::Copper_Dispenser||t==Block_Types::Copper_Dropper||t==Block_Types::Copper_Assembler;}
inline glm::ivec3 direction(uint8_t m){switch(m&7u){case 0:return {0,0,-1};case 1:return {1,0,0};case 2:return {0,0,1};case 3:return {-1,0,0};case 4:return {0,1,0};case 5:return {0,-1,0};default:return {0,0,-1};}}
inline constexpr uint8_t latched=8u, inverted=16u;
inline constexpr int delay=4; // four 20 Hz game ticks
struct Daylight_Curve {
    double gain;
    int sky_darkening;

    int signal(int sky,bool inverse) const {
        const int base=std::clamp(sky-sky_darkening,0,15);
        return inverse?15-base:static_cast<int>(std::lround(base*gain));
    }
};

// Отдельная кривая измерителя: визуальное освещение рендера не меняется.
inline Daylight_Curve daylight_curve(double day_phase,bool raining) {
    constexpr auto pi=std::numbers::pi;
    const auto from_noon=day_phase-.25;
    const auto wrapped=from_noon-std::floor(from_noon);
    const auto eased=.5-.5*std::cos(pi*wrapped);
    const auto angle=(2.*wrapped+eased)*(2.*pi/3.);
    const auto noon=angle<pi?0.:2.*pi;
    const auto sky=std::clamp(2.*std::cos(angle)+.5,0.,1.);
    const auto rain=raining?11./16.:1.;
    return {std::max(0.,std::cos(std::lerp(angle,noon,.2))),
            static_cast<int>(11.*(1.-sky*rain))};
}
}
