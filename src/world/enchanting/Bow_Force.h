#pragma once

#include <algorithm>

namespace Bow_Force {
inline constexpr int max_level=5;

constexpr const char* roman(int level) noexcept {
    constexpr const char* labels[]{"I","II","III","IV","V"};
    return labels[std::clamp(level,1,max_level)-1];
}

// Damage already travels with the arrow. Do not read the weapon or alter
// velocity on impact, where it might have been switched, broken or stowed.
constexpr float arrow_damage(float draw,int level) noexcept {
    const float base=std::max(1.f,6.f*draw);
    return level>=1&&level<=max_level?base*(1.f+.25f*float(level+1)):base;
}
}
