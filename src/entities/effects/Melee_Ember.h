#pragma once

namespace Melee_Ember {
inline constexpr int max_rank=2;
constexpr unsigned pulses(int rank) noexcept {
    return rank>=1&&rank<=max_rank?2u*static_cast<unsigned>(rank):0u;
}
constexpr bool accepted(bool primary,bool targeted,bool survival,float projectile_damage,
                        bool uncredited,float before,float after,bool dying) noexcept {
    return primary&&targeted&&survival&&projectile_damage==0.f&&!uncredited&&after>0.f&&after<before&&!dying;
}
}
