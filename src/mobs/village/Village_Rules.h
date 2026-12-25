#pragma once
// Village rules: geometry, job claims, trading and golem cap. No OpenGL dependencies.
#include <array>
#include <span>
#include <limits>
#include <cstdint>
#include <functional>
#include <optional>
#include <queue>
#include <unordered_set>
#include <vector>

namespace Village {
struct Cell { int x=0,y=0,z=0; bool operator==(const Cell&) const = default; };
struct Cell_Hash { size_t operator()(Cell c) const noexcept {
    uint64_t v=(static_cast<uint64_t>(static_cast<uint32_t>(c.x))*0x9E3779B97F4A7C15ULL) ^
               (static_cast<uint64_t>(static_cast<uint32_t>(c.y))*0xBF58476D1CE4E5B9ULL) ^
               (static_cast<uint64_t>(static_cast<uint32_t>(c.z))*0x94D049BB133111EBULL);
    v^=v>>30;v*=0xBF58476D1CE4E5B9ULL;v^=v>>27;return static_cast<size_t>(v);
} };
struct Cell_Data { bool loaded=false,solid=false,door=false,bed=false,torch=false,hazard=false; };
using Read_Cell=std::function<Cell_Data(Cell)>;
struct Home { Cell bed,door,inside; int floor_area=0; bool operator==(const Home&) const = default; };
inline int golem_limit(int residents) {
    // 5 / 12 / 22 / 35 / 51 / 70 / 92 villagers; never more than 7.
    int threshold=5, step=7, count=0;
    while (count < 7 && residents >= threshold) {++count; threshold+=step;step+=3;}
    return count;
}

// A house is a genuinely enclosed accessible room, not just a bed next to a door.
// Flood fill the accessible floor at bed height. Windows and walls count as opaque
// boundaries, door panels as a boundary with entrance. Every interior cell must
// have a roof no more than 5 blocks above floor. A torch must illuminate the room.
inline std::optional<Home> find_home(Cell bed, const Read_Cell& read) {
    const Cell_Data origin=read(bed);
    if (!origin.loaded || !origin.bed) return std::nullopt;
    constexpr std::array<std::array<int,2>,4> directions{{{{1,0}},{{-1,0}},{{0,1}},{{0,-1}}}};
    auto in_radius=[&](Cell c) {return c.y==bed.y &&
       c.x>=bed.x-11 && c.x<=bed.x+11 && c.z>=bed.z-11 && c.z<=bed.z+11;};
    auto inside=[&](Cell c) {
        const Cell_Data b=read(c),head=read({c.x,c.y+1,c.z});
        return b.loaded && head.loaded && !b.solid && !b.bed && !b.door && !b.hazard &&
               !head.solid && !head.door && !head.hazard;
    };
    std::unordered_set<Cell,Cell_Hash> visited;
    std::queue<Cell> pending;
    for (auto [dx,dz]:directions) {
        Cell c{bed.x+dx,bed.y,bed.z+dz};
        if (inside(c) && visited.insert(c).second) pending.push(c);
    }
    if (pending.empty()) return std::nullopt;
    bool torch=false,door=false,leak=false;
    Cell door_at{},entry{};
    constexpr int max_cells=220;
    while (!pending.empty() && !leak) {
        const Cell c=pending.front();pending.pop();
        if (!in_radius(c) || static_cast<int>(visited.size())>max_cells) {leak=true;break;}
        // Reject open sky and rooms with holes in their roofs.
        bool roof=false;
        for (int dy=2;dy<=5;++dy) {
            const Cell_Data above=read({c.x,c.y+dy,c.z});
            if (!above.loaded) {leak=true;break;}
            if (above.solid) {roof=true;break;}
        }
        if (leak || !roof) {leak=true;break;}
        torch |= read(c).torch || read({c.x,c.y+1,c.z}).torch;
        for (auto [dx,dz]:directions) {
            Cell n{c.x+dx,c.y,c.z+dz};
            if (!in_radius(n)) {leak=true;break;}
            Cell_Data b=read(n);
            torch |= b.torch || read({n.x,n.y+1,n.z}).torch;
            if (b.door || read({n.x,n.y+1,n.z}).door) {
                door=true;door_at=n;entry=c;continue;
            }
            if (inside(n) && visited.insert(n).second) pending.push(n);
        }
    }
    if (leak || !door || !torch || visited.size()<3) return std::nullopt;
    return Home{bed,door_at,entry,static_cast<int>(visited.size())};
}

enum class Profession : uint8_t { Unemployed, Farmer, Archer, Librarian, Hunter, Cook, Smith, Surveyor, Cleric };
inline constexpr uint16_t survey_desk_id=1175;
inline const char* name(Profession p) {
    switch(p) {
        case Profession::Farmer:return "Farmer";
        case Profession::Archer:return "Archer";
        case Profession::Librarian:return "Librarian";
        case Profession::Hunter:return "Hunter";
        case Profession::Cook:return "Cook";
        case Profession::Smith:return "Smith";
        case Profession::Surveyor:return "Surveyor";
        case Profession::Cleric:return "Cleric";
        default:return "Villager";
    }
}
// Stable IDs defined in Block_Types.h. Map remains intentionally data-only.
inline Profession job_for_block(uint16_t b) {
    switch(b) {
        case 533:return Profession::Farmer;
        case 530:return Profession::Archer;
        case 427:return Profession::Librarian;
        case 531:return Profession::Hunter;
        case 532:return Profession::Cook;
        case 534:return Profession::Smith;
        case survey_desk_id:return Profession::Surveyor;
        case 637:return Profession::Cleric; // existing infusion station
        default:return Profession::Unemployed;
    }
}
// A candidate defines the exchange and the merchant's experience/stock,
// not the experience orb awarded to the player.
enum class Offer_Modifier:uint8_t { None, Book, Equipment, Dye, Tipped, Ocean_Map, Heathwatch_Map };
inline constexpr bool chart_modifier(Offer_Modifier m)noexcept{return m==Offer_Modifier::Ocean_Map||m==Offer_Modifier::Heathwatch_Map;}
struct Offer {
    uint16_t cost=0;
    int cost_count=0;
    uint16_t result=0;
    int result_count=0;
    uint8_t max_uses=0;
    uint8_t merchant_xp=0;
    float price_multiplier=.05f;
    uint16_t extra_cost=0;
    uint8_t extra_count=0;
    Offer_Modifier modifier=Offer_Modifier::None;
    uint8_t modifier_min=0,modifier_max=0;
};
inline constexpr unsigned trade_offer_count=10;
inline constexpr unsigned trade_rank_count=5;
inline constexpr unsigned offers_per_rank=2;
inline constexpr std::array<unsigned,trade_rank_count> rank_xp{0,10,70,150,250};
inline constexpr uint64_t trade_mix(uint64_t x) noexcept {
    x+=0x9e3779b97f4a7c15ULL;
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    return x^(x>>31);
}
inline constexpr unsigned merchant_level(unsigned xp) noexcept {
    return xp>=250?5:xp>=150?4:xp>=70?3:xp>=10?2:1;
}
// Catalog entries live separately from the village geometry and owner logic.
// A stable rank slot addresses the chosen candidate; a one-entry pool exposes
// only its first slot, never a duplicate.
std::span<const Offer> career_pool(Profession p,unsigned rank) noexcept;
inline std::span<const Offer> offers(Profession p) noexcept{return career_pool(p,1);}
inline constexpr unsigned offer_rank(unsigned slot) noexcept{return slot/offers_per_rank+1;}
inline unsigned offer_choice(Profession p,unsigned slot,uint64_t key) noexcept {
    const auto pool=career_pool(p,offer_rank(slot));
    const unsigned count=unsigned(pool.size());
    if(!count||(slot%offers_per_rank&&count<2))return std::numeric_limits<unsigned>::max();
    const auto rank=offer_rank(slot);
    // The two previously empty cartographer rank slots now contain guaranteed maps.
    // Existing compass/banner stock stays attached to the original first slot.
    if(p==Profession::Surveyor&&(rank==3||rank==5)&&count==2)return slot%offers_per_rank;
    const auto h=trade_mix(key^(uint64_t(p)<<32)^(uint64_t(rank)*0x9e3779b97f4a7c15ULL));
    const unsigned first=h%count;
    return slot%offers_per_rank==0?first:(first+1+unsigned((h>>32)%(count-1)))%count;
}
inline Offer offer_at(Profession p,unsigned slot,uint64_t key=0) noexcept {
    if(slot>=trade_offer_count)return {};
    const auto pool=career_pool(p,offer_rank(slot));
    const auto choice=offer_choice(p,slot,key);
    return choice<pool.size()?pool[choice]:Offer{};
}
// Map slots independently of the special chart IDs 703/704.
constexpr int trade_output_id(unsigned slot) noexcept {return slot<3?700+int(slot):702+int(slot);}
constexpr int trade_slot(int output) noexcept {
    return output>=700&&output<703?output-700:output>=705&&output<702+int(trade_offer_count)?output-702:-1;
}
} // namespace Village
