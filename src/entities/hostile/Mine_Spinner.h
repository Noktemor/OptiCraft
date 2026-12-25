#ifndef OPTICRAFT_MINE_SPINNER_H
#define OPTICRAFT_MINE_SPINNER_H
#include "core/game/Difficulty_Rules.h"

namespace Mine_Spinner {
inline constexpr float visual_scale=.60f;
constexpr float poison_seconds(int difficulty) noexcept {
    switch(Difficulty_Rules::clamp(difficulty)){
        case Difficulty_Rules::normal:return 7.f;
        case Difficulty_Rules::hard:return 15.f;
        default:return 0.f;
    }
}
inline constexpr float local_radius=16.f;
inline constexpr unsigned max_active=5;
inline constexpr unsigned max_hostiles=128;
inline constexpr int query_radius=26;

constexpr bool near_observer(float horizontal_sq,float dy) noexcept{
    return horizontal_sq>=6.f*6.f&&horizontal_sq<=query_radius*query_radius&&dy>=-7.f&&dy<=7.f;
}
constexpr bool dark_enough(unsigned packed_light) noexcept{
    return (packed_light&15u)<=7u&&((packed_light>>4)&15u)<=7u;
}
constexpr bool poison_landed(bool sourced,bool survived,int before,int after,
                             unsigned absorption_before,unsigned absorption_after) noexcept{
    return sourced&&survived&&(after<before||absorption_after<absorption_before);
}
}
#endif
