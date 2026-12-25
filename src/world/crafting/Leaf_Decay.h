#pragma once
#include "world/crafting/Plant_Harvest.h"
#include <array>
#include <cstdint>
#include <optional>

namespace Leaf_Decay {
using B=Block_Types;
// Only interpreted on leaf IDs; generated foliage has zero metadata.
inline constexpr uint8_t persistent_bit=0x20;
inline constexpr int radius=6, max_radius=15, side=2*max_radius+1, volume=side*side*side;
// Imported palm templates use a long frond chain. Jungle/cherry and mangrove
// have a few longer branches; do not destroy an intact original crown.
inline constexpr int reach(B b) noexcept{
    return b==B::Palm_Leaves?15:(b==B::Jungle_Leaves||b==B::Cherry_Leaves)?8:b==B::Mangrove_Leaves?7:radius;
}
inline constexpr unsigned count_for(int r) noexcept{return unsigned((4*r*r*r+6*r*r+8*r)/3);}
inline constexpr unsigned scan_budget=192, check_budget=16;
inline constexpr std::array<glm::ivec3,6> neighbors{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
inline constexpr bool log(B b) noexcept {
    switch(b){
        case B::Oak_Log:case B::Birch_Log:case B::Spruce_Log:case B::Jungle_Log:case B::Acacia_Log:
        case B::Slimewood_Log:case B::Beech_Log:case B::Redwood_Log:case B::Mangrove_Log:case B::Willow_Log:
        case B::Skywood_Log:case B::Glowwood_Log:case B::Baobab_Log:case B::Palm_Log:case B::Cherry_Log:case B::Aspen_Log:return true;
        default:return false;
    }
}
inline constexpr bool leaf(B b) noexcept{return Plant_Harvest::leaves(b);}
inline constexpr int abs_i(int v) noexcept{return v<0?-v:v;}
inline constexpr auto offsets=[]{
    std::array<glm::ivec3,count_for(max_radius)> out{};size_t n=0;
    for(int d=1;d<=max_radius;++d)for(int y=-d;y<=d;++y)
        for(int z=-(d-abs_i(y));z<=d-abs_i(y);++z){
            const int x=d-abs_i(y)-abs_i(z);
            out[n++]={x,y,z};if(x)out[n++]={-x,y,z};
        }
    return out;
}();
enum class Support { Attached, Detached, Unknown };
inline constexpr size_t index(glm::ivec3 p) noexcept{
    return size_t(p.x+max_radius)+side*(size_t(p.z+max_radius)+side*size_t(p.y+max_radius));
}
// Bounded breadth-first, only through six-connected leaf cells. A missing
// section is not air and can never cause a destructive decision.
template<class Read>
Support support(glm::ivec3 root,Read&& read,int limit=radius){
    struct Node {glm::ivec3 offset;uint8_t distance;};
    std::array<Node,count_for(max_radius)+1> queue;
    std::array<uint64_t,(volume+63)/64> seen{};
    const auto visit=[&](size_t n){auto& word=seen[n>>6];const uint64_t mask=uint64_t(1)<<(n&63);if(word&mask)return false;word|=mask;return true;};
    limit=limit<1?1:limit>max_radius?max_radius:limit;
    size_t head=0,tail=1;bool unknown=false;queue[0]={{0,0,0},0};visit(index({0,0,0}));
    while(head<tail){
        const auto node=queue[head++];
        for(const auto step:neighbors){
            const auto q=node.offset+step;const auto distance=uint8_t(node.distance+1);
            if(distance>limit)continue;
            if(!visit(index(q)))continue;
            const auto b=read(root+q);
            if(!b){unknown=true;continue;}
            if(log(*b))return Support::Attached;
            if(leaf(*b)&&distance<limit)queue[tail++]={q,distance};
        }
    }
    return unknown?Support::Unknown:Support::Detached;
}
}
