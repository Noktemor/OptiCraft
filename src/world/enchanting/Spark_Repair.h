#pragma once

namespace Spark_Repair {
// Distinct from Frost Step (lanes 0–3). Reuses the existing fishing book
// roll so neither the book rate nor the RNG draw count is changed.
inline constexpr bool fishing_treasure(unsigned roll) noexcept {
    return (roll & 12u)==4u;
}
// One pickup goes to one item. The caller skips fully repaired items.
inline constexpr int repair_one(int& damage, int xp) noexcept {
    if(damage<=0 || xp<=0)return xp;
    const int cost=damage/2+damage%2;
    // Avoid xp*2 overflow; partial spending is bounded by the int damage.
    if(xp>=cost){damage=0;return xp-cost;}
    damage-=xp*2;
    return 0;
}
}
