#pragma once

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

// Игровой финал Солнца: короткая погоня, нарастающий свет и ровно один взрыв.
namespace Celestial_Death {
struct Solar_Blast { glm::ivec3 center; bool night; };
struct Solar_Light { glm::vec3 center; float radius; float intensity; };

inline constexpr float solar_charge_seconds = 1.65f;
inline constexpr float solar_remain_seconds = .20f;
inline constexpr float moon_settle_seconds = .20f;
inline constexpr float moon_pivot_y = 1.47f;

// Скорости хранятся отдельно от позы: потеряв опору, принцесса
// одновременно ускоряется вниз и начинает вращаться вокруг таза.
struct Lunar_Fall {
    float downward_speed = 1.15f;
    float backward_angle = 0.f;
    float angular_speed = 23.f;
    float settled_visual_y = 0.f;

    float advance(float dt) {
        downward_speed = std::min(21.f, downward_speed + 15.f * dt);
        const float lever = std::sin(glm::radians(backward_angle));
        angular_speed = std::min(155.f, angular_speed + (76.f + 100.f * lever) * dt);
        backward_angle = std::min(90.f, backward_angle + angular_speed * dt);
        return downward_speed * dt;
    }
};
inline constexpr float moon_remain_seconds = 1.2f;
inline constexpr float solar_radius = 38.f;

inline float ease(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float light_intensity(float time, float time_after_blast) {
    if (time_after_blast > 0.f)
        return 7.f * (1.f - ease(time_after_blast / solar_remain_seconds));
    return .20f + 6.8f * ease(time / solar_charge_seconds);
}

inline float blast_radius(bool night) {
    // Радиус обычного игрового динамита — 4 блока. Мощность настраивается
    // по объёму, а разрушение всё так же зависит от сопротивления блоков.
    return 4.f * std::cbrt(night ? 30.f : 20.f);
}

inline int blast_damage(bool night) { return night ? 45 : 36; }

}
