#ifndef OPTICRAFT_PREPARED_CHEST_PUBLICATION_H
#define OPTICRAFT_PREPARED_CHEST_PUBLICATION_H
#include <cassert>
#include <cstdint>
#include <limits>
#include <utility>
#include <glm/glm.hpp>

// World-owner only. The destination must have reserved enough buckets for
// every staged node, and every key must be absent. Node transfer allocates no
// storage (both maps have the same allocator). Pairing only touches live nodes
// after successful insertion, never a neighbor during fallible preparation.
namespace Prepared_Chest_Publication {
template<class Entity_Type>
constexpr bool paired_storage(Entity_Type t) {
    if(t==Entity_Type::Chest)return true;
    if constexpr(requires{Entity_Type::Signal_Chest;})return t==Entity_Type::Signal_Chest;
    return false;
}
template<class Map>
bool prepare(Map& live, const Map& staged) {
    if (staged.size() > live.max_size()-live.size()) return false;
    for (const auto& [pos, entity] : staged) {
        if (live.contains(pos) || !paired_storage(entity.type) || entity.has_pair()) return false;
    }
    if (!staged.empty()) live.reserve(live.size()+staged.size());
    return true;
}
template<class Map>
auto& publish(Map& live, Map& staged, const glm::ivec3& pos) {
    auto node=staged.extract(pos);
    assert(!node.empty());
    auto result=live.insert(std::move(node));
    assert(result.inserted);
    auto& entity=result.position->second;
    constexpr int dx[]{1,-1,0,0}, dz[]{0,0,1,-1};
    for(int i=0;i<4;++i) {
        if ((dx[i]>0 && pos.x==std::numeric_limits<int>::max()) ||
            (dx[i]<0 && pos.x==std::numeric_limits<int>::min()) ||
            (dz[i]>0 && pos.z==std::numeric_limits<int>::max()) ||
            (dz[i]<0 && pos.z==std::numeric_limits<int>::min())) continue;
        const auto neighbor=live.find(pos+glm::ivec3(dx[i],0,dz[i]));
        if(neighbor==live.end() || neighbor->second.type!=entity.type || neighbor->second.has_pair()) continue;
        entity.paired_dx=static_cast<int8_t>(dx[i]); entity.paired_dz=static_cast<int8_t>(dz[i]);
        neighbor->second.paired_dx=static_cast<int8_t>(-dx[i]); neighbor->second.paired_dz=static_cast<int8_t>(-dz[i]);
        break;
    }
    return entity;
}
}
#endif
