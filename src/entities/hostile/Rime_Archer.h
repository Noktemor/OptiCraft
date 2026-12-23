#ifndef OPTICRAFT_RIME_ARCHER_H
#define OPTICRAFT_RIME_ARCHER_H
#include <cstdint>

namespace Rime_Archer {
enum class Arrow_Mark : std::uint8_t { None, Rime };
inline constexpr unsigned population_cap=2;
inline constexpr float slow_seconds=6.f;
constexpr bool habitat(bool overworld,bool night,bool snow_biome,bool sky_exposed,
                       int ground_y,int natural_surface_y) noexcept {
    const auto dy=static_cast<long long>(ground_y)-natural_surface_y;
    return overworld&&night&&snow_biome&&sky_exposed&&dy>=-1&&dy<=1;
}
constexpr bool can_replace(unsigned living,bool off_cooldown) noexcept{
    return living<population_cap&&off_cooldown;
}
constexpr bool valid_source(Arrow_Mark mark,bool hostile,bool automated,bool guardian,
                            bool stock_arrow,int count) noexcept {
    return mark==Arrow_Mark::None ||
        (mark==Arrow_Mark::Rime&&hostile&&!automated&&!guardian&&stock_arrow&&count==1);
}
constexpr bool direct_player_arrow(Arrow_Mark mark,bool player_target,bool entity,
                                   bool automated,bool guardian,bool stock_arrow) noexcept{
    return mark==Arrow_Mark::Rime&&player_target&&entity&&!automated&&!guardian&&stock_arrow;
}
}
#endif
