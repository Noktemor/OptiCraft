#pragma once
// Nether species and habitat contract. Existing Hostile_Kind numeric IDs stay stable
// so OC_WILD_3 records from earlier versions continue loading unchanged.
#include "entities/hostile/Hostile_Mob.h"
#include <array>

namespace Nether_Fauna {
inline constexpr std::array<Hostile_Kind,5> kinds{
    Hostile_Kind::Emberback,
    Hostile_Kind::BloodrootFang,
    Hostile_Kind::AzurePhantom,
    Hostile_Kind::EchoWailer,
    Hostile_Kind::BasaltHopper
};
inline constexpr bool is_native(Hostile_Kind kind) {
    return kind >= Hostile_Kind::Emberback && kind <= Hostile_Kind::BasaltHopper;
}
inline constexpr int habitat(Hostile_Kind kind) {
    switch(kind){
        case Hostile_Kind::Emberback: return 0;      // Ember Barrens
        case Hostile_Kind::BloodrootFang: return 1;  // Bloodroot Groves
        case Hostile_Kind::AzurePhantom: return 2;   // Azure Sporewoods
        case Hostile_Kind::EchoWailer: return 3;     // Echo Valleys
        case Hostile_Kind::BasaltHopper: return 4;   // Obsidian Deltas
        default: return -1;
    }
}
inline constexpr bool habitat_allows(Hostile_Kind kind,int biome){return habitat(kind)==biome;}
inline constexpr bool territorial(Hostile_Kind kind){return kind==Hostile_Kind::BloodrootFang;}
inline constexpr bool ranged(Hostile_Kind kind){return kind==Hostile_Kind::EchoWailer;}
inline constexpr bool evasive(Hostile_Kind kind){return kind==Hostile_Kind::AzurePhantom;}
inline constexpr bool leaper(Hostile_Kind kind){return kind==Hostile_Kind::BasaltHopper;}
}
