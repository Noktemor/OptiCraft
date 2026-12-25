#pragma once
namespace Aquatic {
// Persisted kind numbers. Append only; the name is historical.
enum class Kind { Fish, Jellyfish, Dolphin, Squid, Turtle, Axolotl, Cat, Dog, Rabbit, GiantJellyfish, SlimeJellyfish, Wolf, Ocelot, CrestedWhistler, Sporeback, Bat, Llama, Count };
constexpr bool ground_lead(Kind k) noexcept {
    return k==Kind::Cat||k==Kind::Dog||k==Kind::Rabbit||k==Kind::Wolf||k==Kind::Ocelot||k==Kind::Sporeback||k==Kind::Llama;
}
constexpr bool supports_lead(Kind k) noexcept {return ground_lead(k)||k==Kind::CrestedWhistler;}
}
