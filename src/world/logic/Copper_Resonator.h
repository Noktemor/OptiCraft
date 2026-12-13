#pragma once

#include <cstdint>

namespace Copper_Resonator {
// 25 хроматических ступеней. Бит удержания не меняется при настройке.
constexpr uint8_t pitch_mask=31u,latched=32u;
constexpr int notes=25;
inline constexpr unsigned pitch(uint8_t m){return (m&pitch_mask)%notes;}
inline constexpr uint8_t tune(uint8_t m){
    return static_cast<uint8_t>((m&~pitch_mask)|((pitch(m)+1u)%notes));
}
}
