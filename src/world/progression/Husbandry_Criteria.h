#pragma once
#include <cstdint>
#include <bit>
namespace Husbandry {
enum class Species : unsigned { Pig,Cow,Sheep,Chicken,Horse,Donkey,Mule,Wolf,Dog,Cat,Rabbit,Llama,Sporeback,Axolotl,Ocelot,Count };
using Mask=uint32_t;
constexpr Mask bit(Species species) noexcept {const auto n=unsigned(species);return n<unsigned(Species::Count)?Mask(1)<<n:0;}
inline constexpr Mask all=(Mask(1)<<unsigned(Species::Count))-1;
inline constexpr Mask required=all & ~bit(Species::Axolotl);
inline constexpr unsigned required_count=std::popcount(required);
}
