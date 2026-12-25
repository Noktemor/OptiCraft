#pragma once
namespace Food_Risk {
inline constexpr float chicken_hunger_seconds=30.f;
inline constexpr float spider_eye_poison_seconds=5.f;
constexpr bool chicken_hunger(int roll) noexcept{return roll>=0&&roll<30;}
}
