#pragma once
#include <cstdint>

// Формат формы медного провода не хранится в чанке: его рассчитывают по соседям.
// Напольный провод имеет три состояния в каждом направлении: нет связи,
// плоская ветвь, ветвь с подъёмом. 3^4 = 81 форма, без потери четырёх подъёмов.
// Настенные формы занимают следующие 128 индексов (4 стороны * 16 ветвей * 2 перехода).
namespace Copper_Wire_Shape {
inline constexpr uint8_t floor_count = 81;
inline constexpr uint8_t wall_count = 128;

struct State {
    uint8_t mount = 0;
    uint8_t arms = 0;
    uint8_t rises = 0;
    bool floor_bridge = false;
};

inline constexpr uint8_t encode_floor(uint8_t arms, uint8_t rises) {
    const uint8_t weights[4] = {1u, 3u, 9u, 27u};
    unsigned result = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned mask = 1u << i;
        const unsigned digit = (rises & mask) ? 2u : (arms & mask) ? 1u : 0u;
        result += digit * weights[i];
    }
    return static_cast<uint8_t>(result);
}

inline constexpr uint8_t encode_wall(uint8_t mount, uint8_t arms, bool floor_bridge) {
    return static_cast<uint8_t>(floor_count + (mount - 1u) * 32u + (arms & 15u) * 2u +
                                (floor_bridge ? 1u : 0u));
}

inline constexpr State decode(uint8_t encoded) {
    State s{};
    if (encoded < floor_count) {
        unsigned value = encoded;
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned digit = value % 3u;
            value /= 3u;
            if (digit) s.arms |= static_cast<uint8_t>(1u << i);
            if (digit == 2u) s.rises |= static_cast<uint8_t>(1u << i);
        }
    } else if (encoded < floor_count + wall_count) {
        const unsigned value = encoded - floor_count;
        s.mount = static_cast<uint8_t>(1u + value / 32u);
        s.arms = static_cast<uint8_t>((value % 32u) / 2u);
        s.floor_bridge = (value & 1u) != 0u;
    }
    return s;
}
}
