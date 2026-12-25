#pragma once

// Persistent IDs: append kinds only. Slot 13 remains reserved.
enum class Hostile_Kind { Zombie, Skeleton, Spider, SporeCrawler, RiftScarab, Witch, Slime, DuskHarrow, Emberback, BloodrootFang, AzurePhantom, EchoWailer, BasaltHopper, HeathwatchWeaver=14, StoneBorer=15, DuneWorn=16, RimeArcher=17, MineSpinner=18, EmberScrapper=19, StormRider=20, StormOmen=21, HeathwatchWisp=22, HeathwatchGuard=23, Count };

constexpr bool skeleton_archer(Hostile_Kind kind) noexcept {
    return kind==Hostile_Kind::Skeleton||kind==Hostile_Kind::RimeArcher;
}


// Species traits shared by instant healing inversion and timed immunity.
constexpr bool undead_hostile(Hostile_Kind kind) noexcept {
    return kind==Hostile_Kind::Zombie||kind==Hostile_Kind::DuneWorn||skeleton_archer(kind);
}
constexpr bool poison_immune_hostile(Hostile_Kind kind) noexcept {
    return undead_hostile(kind)||kind==Hostile_Kind::Spider||kind==Hostile_Kind::MineSpinner;
}
