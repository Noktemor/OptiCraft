#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
namespace Equine_Jump_Profile {
// Grade zero is the standard legacy/spectral mount. New ground equines
// carry one of five stable athletic grades, independent of coat markings.
constexpr bool valid(unsigned grade) noexcept {return grade<=5;}
constexpr unsigned effective(unsigned grade) noexcept {return grade>=1&&grade<=5?grade:3;}
constexpr float maximum_speed(float base,unsigned grade) noexcept {
    return base+float(int(effective(grade))-3);
}
template<class RNG> uint8_t sample(RNG& rng) {
    return uint8_t(std::uniform_int_distribution<unsigned>(1,5)(rng));
}
template<class RNG> uint8_t inherit(unsigned a,unsigned b,RNG& rng) {
    const auto roll=sample(rng);
    return uint8_t(std::clamp((effective(a)+effective(b)+unsigned(roll)+1u)/3u,1u,5u));
}
}
