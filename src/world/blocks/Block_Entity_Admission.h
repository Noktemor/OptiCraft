#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/blocks/Prepared_Chest_Publication.h"
#include <array>

// World-owner only. All allocating operations happen before the grid commit.
// Failure leaves neither a new entity nor an orphaned tick-index entry.
namespace Block_Entity_Admission {
template<class Map, class Processing, class Hoppers, class Resident>
bool insert(Map& live, Processing& processing, Hoppers& hoppers, Resident& resident_hoppers,
            const glm::ivec3& pos, const glm::ivec3& chunk, Block_Entity_Type type, bool resident) {
    const std::array<int,3> p{pos.x,pos.y,pos.z}, c{chunk.x,chunk.y,chunk.z};
    if (type==Block_Entity_Type::None || live.contains(pos) || processing.contains(c,p) ||
        hoppers.contains(p) || resident_hoppers.contains(p)) return false;
    if (shared_chest_entity(type)) {
        Map staged;
        staged.emplace(pos,Block_Entity::make(type));
        if (!Prepared_Chest_Publication::prepare(live,staged)) return false;
        Prepared_Chest_Publication::publish(live,staged,pos);
        return true;
    }
    auto [it, inserted]=live.try_emplace(pos,Block_Entity::make(type));
    if (!inserted) return false;
    try {
        if (indexed_block_entity(type))
            processing.insert(c,p,it->second,resident);
        if (type==Block_Entity_Type::Hopper) {
            hoppers.insert(p);
            if (resident) resident_hoppers.insert(p);
        }
    } catch (...) {
        // Erase the pointer index before destroying the owner. All erases are
        // allocation-free, and insert() on the processing index is strong.
        processing.erase(c,p);
        resident_hoppers.erase(p);
        hoppers.erase(p);
        live.erase(it);
        throw;
    }
    return true;
}
}
