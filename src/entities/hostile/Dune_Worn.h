#ifndef OPTICRAFT_DUNE_WORN_H
#define OPTICRAFT_DUNE_WORN_H

namespace Dune_Worn {
inline constexpr unsigned population_cap=2;
inline constexpr float hunger_seconds=12.f;

// The ordinary zombie spawn has already passed light and resident-ground
// checks. Only a natural top-level, fully sky-lit Desert column can share
// its quota with a dune worn; the night cycle controls effective light.
constexpr bool habitat(bool overworld,bool night,bool hot_desert,bool open_sky,
                       int ground_y,int natural_surface_y) noexcept {
    const auto height_delta=static_cast<long long>(ground_y)-natural_surface_y;
    return overworld&&night&&hot_desert&&open_sky&&height_delta>=-1&&height_delta<=1;
}
constexpr bool replacement(unsigned existing,int roll,bool off_cooldown) noexcept {
    // 1/2 chance, using a stream independent of the existing spawn positions.
    return existing<population_cap&&off_cooldown&&roll==0;
}
constexpr bool hunger_landed(bool tagged_melee,bool survived,int before,int after,
                             unsigned absorption_before,unsigned absorption_after) noexcept{
    return tagged_melee&&survived&&(after<before||absorption_after<absorption_before);
}
}
#endif
