#include "mobs/village/Village_Rules.h"
// Independent OptiCraft catalog: numeric trade rules of compatible Java 26.4.1 offers
// translated to original item IDs. No original assets/code or serialized trade files.
namespace Village { namespace {
constexpr std::array<Offer,5> farmer_1{{
    {71,20,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {615,26,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {72,22,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {1059,15,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,614,6,16,1,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> farmer_2{{
    {946,6,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,1065,4,12,5,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,134,4,16,5,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> farmer_3{{
    {535,3,1069,18,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {947,4,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> farmer_4{{
    {535,1,943,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,1056,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> farmer_5{{
    {535,3,1067,3,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,4,1090,3,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> archer_1{{
    {77,32,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,645,16,12,1,0.05f,0,0,Offer_Modifier::None,0,0},
    {13,10,1300,10,12,1,0.05f,535,1,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> archer_2{{
    {1300,26,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,644,1,12,5,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> archer_3{{
    {974,14,535,1,16,20,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> archer_4{{
    {623,24,535,1,16,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,644,1,3,15,0.05f,0,0,Offer_Modifier::Equipment,5,19},
}};
constexpr std::array<Offer,2> archer_5{{
    {973,8,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,1024,5,12,30,0.05f,645,5,Offer_Modifier::Tipped,0,0},
}};
constexpr std::array<Offer,3> librarian_1{{
    {506,24,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,0,679,1,12,1,0.20f,507,1,Offer_Modifier::Book,0,0},
    {535,9,1319,1,12,1,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> librarian_2{{
    {507,4,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,0,679,1,12,5,0.20f,507,1,Offer_Modifier::Book,0,0},
    {535,1,416,1,12,5,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> librarian_3{{
    {1230,5,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,0,679,1,12,10,0.20f,507,1,Offer_Modifier::Book,0,0},
    {535,1,260,4,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,4> librarian_4{{
    {1231,2,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,0,679,1,12,15,0.20f,507,1,Offer_Modifier::Book,0,0},
    {535,5,1180,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,4,1179,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> librarian_5{{
    {535,3,422,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> hunter_1{{
    {143,6,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,3,146,1,12,1,0.20f,0,0,Offer_Modifier::Dye,0,0},
    {535,7,145,1,12,1,0.20f,0,0,Offer_Modifier::Dye,0,0},
}};
constexpr std::array<Offer,3> hunter_2{{
    {1300,26,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,5,144,1,12,5,0.20f,0,0,Offer_Modifier::Dye,0,0},
    {535,4,147,1,12,5,0.20f,0,0,Offer_Modifier::Dye,0,0},
}};
constexpr std::array<Offer,2> hunter_3{{
    {1084,9,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,7,145,1,12,1,0.20f,0,0,Offer_Modifier::Dye,0,0},
}};
constexpr std::array<Offer,1> hunter_4{{
    {535,6,1234,1,12,15,0.20f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> hunter_5{{
    {535,6,1277,1,12,30,0.20f,0,0,Offer_Modifier::None,0,0},
    {535,5,144,1,12,5,0.20f,0,0,Offer_Modifier::Dye,0,0},
}};
constexpr std::array<Offer,4> cook_1{{
    {621,14,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {53,7,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {1082,4,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,1086,1,12,1,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> cook_2{{
    {138,15,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,54,5,16,5,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,622,8,16,5,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> cook_3{{
    {1177,7,535,1,16,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {73,10,535,1,16,20,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> cook_4{{
    {528,10,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> cook_5{{
    {35,10,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,5> smith_1{{
    {138,15,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,88,1,12,1,0.20f,0,0,Offer_Modifier::None,0,0},
    {535,1,89,1,12,1,0.20f,0,0,Offer_Modifier::None,0,0},
    {535,1,87,1,12,1,0.20f,0,0,Offer_Modifier::None,0,0},
    {535,1,91,1,12,1,0.20f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> smith_2{{
    {78,4,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,36,425,1,12,5,0.20f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,5> smith_3{{
    {1300,30,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,93,1,3,10,0.20f,0,0,Offer_Modifier::Equipment,5,19},
    {535,2,94,1,3,10,0.20f,0,0,Offer_Modifier::Equipment,5,19},
    {535,3,92,1,3,10,0.20f,0,0,Offer_Modifier::Equipment,5,19},
    {535,4,101,1,3,10,0.20f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,3> smith_4{{
    {535,12,98,1,3,15,0.20f,0,0,Offer_Modifier::Equipment,5,19},
    {535,5,99,1,3,15,0.20f,0,0,Offer_Modifier::Equipment,5,19},
    {80,1,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> smith_5{{
    {535,13,97,1,3,30,0.20f,0,0,Offer_Modifier::Equipment,5,19},
}};
constexpr std::array<Offer,2> surveyor_1{{
    {506,24,535,1,12,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,7,963,1,12,1,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> surveyor_2{{
    {410,11,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> surveyor_3{{
    {1179,1,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,13,964,1,12,10,0.20f,1179,1,Offer_Modifier::Ocean_Map,0,0},
}};
constexpr std::array<Offer,16> surveyor_4{{
    {535,7,926,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,844,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,845,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,846,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,855,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,847,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,848,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,849,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,850,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,851,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,853,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,854,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,856,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,857,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,858,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,2,859,1,12,15,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> surveyor_5{{
    {535,8,892,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,14,964,1,12,30,0.20f,1179,1,Offer_Modifier::Heathwatch_Map,0,0},
}};
constexpr std::array<Offer,2> cleric_1{{
    {1120,32,535,1,16,2,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,156,2,12,1,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> cleric_2{{
    {79,3,535,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,1,503,1,12,5,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> cleric_3{{
    {1085,2,535,1,12,20,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,4,1121,1,12,10,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,1> cleric_4{{
    {814,9,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
constexpr std::array<Offer,2> cleric_5{{
    {1095,22,535,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
    {535,3,1343,1,12,30,0.05f,0,0,Offer_Modifier::None,0,0},
}};
} // namespace
std::span<const Offer> career_pool(Profession profession,unsigned rank) noexcept {
    if(rank<1||rank>trade_rank_count)return {};
    switch(profession){
    case Profession::Farmer: { const std::array<std::span<const Offer>,5> pools{farmer_1, farmer_2, farmer_3, farmer_4, farmer_5};return pools[rank-1]; }
    case Profession::Archer: { const std::array<std::span<const Offer>,5> pools{archer_1, archer_2, archer_3, archer_4, archer_5};return pools[rank-1]; }
    case Profession::Librarian: { const std::array<std::span<const Offer>,5> pools{librarian_1, librarian_2, librarian_3, librarian_4, librarian_5};return pools[rank-1]; }
    case Profession::Hunter: { const std::array<std::span<const Offer>,5> pools{hunter_1, hunter_2, hunter_3, hunter_4, hunter_5};return pools[rank-1]; }
    case Profession::Cook: { const std::array<std::span<const Offer>,5> pools{cook_1, cook_2, cook_3, cook_4, cook_5};return pools[rank-1]; }
    case Profession::Smith: { const std::array<std::span<const Offer>,5> pools{smith_1, smith_2, smith_3, smith_4, smith_5};return pools[rank-1]; }
    case Profession::Surveyor: { const std::array<std::span<const Offer>,5> pools{surveyor_1, surveyor_2, surveyor_3, surveyor_4, surveyor_5};return pools[rank-1]; }
    case Profession::Cleric: { const std::array<std::span<const Offer>,5> pools{cleric_1, cleric_2, cleric_3, cleric_4, cleric_5};return pools[rank-1]; }
    default:return {};
    }
}
} // namespace Village
