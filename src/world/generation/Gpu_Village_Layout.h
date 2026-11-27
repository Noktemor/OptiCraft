#pragma once
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

// Native compute layout ABI. A site is an accepted Village_Site, not a CPU
// Village_Plan. The height provider only samples the generated coordinates.
namespace Gpu_Village_Layout {
inline constexpr uint32_t road_slots=109, house_slots=10, streets=4;
inline constexpr uint32_t first_house=1+streets*road_slots;
inline constexpr uint32_t slots=first_house+streets*house_slots;
inline constexpr uint32_t max_sites=1024, groups_x=(slots+63)/64;
inline constexpr int32_t min_radius=60,max_radius=120, margin=132;
inline constexpr uint32_t query_phase=0,resolve_phase=1;
inline constexpr int32_t invalid=0,road=1;
constexpr int32_t building(uint32_t id,uint32_t rotation) {return int32_t(2+id*4+rotation);}
struct alignas(16) Site {int32_t x,z,radius;uint32_t seed;};
// code=0 inactive; code=1 road; code>=2 encodes template and rotation.
// For houses corners are ordered front+, front-, back+, back-.
struct alignas(16) Query {int32_t x,z,code,reserved; int32_t corners[8];};
struct Heights {int32_t y[5];}; // base sample then four corners for houses
struct alignas(16) Result {int32_t x,y,z,code;};
struct Push {uint32_t count,phase;};
static_assert(sizeof(Site)==16 && sizeof(Query)==48 && sizeof(Heights)==20 && sizeof(Result)==16 && sizeof(Push)==8);
static_assert(std::is_standard_layout_v<Query> && std::is_trivially_copyable_v<Query>);
static_assert(slots==477 && groups_x==8);
inline bool valid(const Site& s) noexcept {
    constexpr int32_t lo=std::numeric_limits<int32_t>::min()+margin;
    constexpr int32_t hi=std::numeric_limits<int32_t>::max()-margin;
    return s.radius>=min_radius && s.radius<=max_radius && s.x>=lo && s.x<=hi && s.z>=lo && s.z<=hi;
}
inline bool prepare(std::span<const Site> sites,uint32_t phase,Push& out) noexcept {
    if(sites.empty()||sites.size()>max_sites||phase>resolve_phase)return false;
    for(const Site& s:sites)if(!valid(s))return false;
    out={uint32_t(sites.size()),phase};return true;
}
// Dispatch (groups_x,count,1). Query -> height sampler -> resolve: a compute
// write/read dependency is needed between each pass. Both buffers use site-major
// indexing; result order is well, street-major roads, street-major houses.
// Inactive entries are zero; heights must use the world's integer height range.
}
