#include "world/blocks/World_Container_Binding.h"

#include "world/blocks/Block_Entity.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/logic/Hopper.h"

#include <glm/geometric.hpp>
#include <utility>

World_Container_Binding::Selection World_Container_Binding::resolve(
    Chunk_Manager& chunks, glm::ivec3 clicked, Block_Entity& clicked_entity) {
    auto anchor = clicked;
    auto* primary = &clicked_entity;
    auto* paired = chunks.get_paired_block_entity(clicked.x, clicked.y, clicked.z);
    if (shared_chest_entity(primary->type) && paired && paired->type == primary->type &&
        paired->paired_dx == -primary->paired_dx && paired->paired_dz == -primary->paired_dz) {
        const auto other = clicked + glm::ivec3(primary->paired_dx, 0, primary->paired_dz);
        // Верхние три ряда двойного сундука не зависят от выбранной половины.
        if (Hopper::paired_partner_first(chunks.get_block_meta_world(clicked.x, clicked.y, clicked.z),
                                        chunks.get_block_meta_world(other.x, other.y, other.z),
                                        primary->paired_dx, primary->paired_dz)) {
            anchor = other;
            std::swap(primary, paired);
        }
    }
    return {anchor, primary, paired,
            paired ? std::optional{anchor + glm::ivec3(primary->paired_dx, 0, primary->paired_dz)} : std::nullopt};
}

void World_Container_Binding::bind(const Selection& selection) noexcept {
    m_anchor = selection.anchor;
    m_peer = selection.peer;
    m_paired = selection.paired;
    m_anchor_chunk_instance.reset();
    m_active = true;
}

void World_Container_Binding::bind_personal_anchor(glm::ivec3 anchor,
                                                  std::uint64_t chunk_instance) noexcept {
    bind({anchor,nullptr,nullptr,std::nullopt});
    m_anchor_chunk_instance=chunk_instance;
}
void World_Container_Binding::clear() noexcept {
    m_active = false;
    m_peer.reset();
    m_anchor_chunk_instance.reset();
    m_paired = nullptr;
}

bool World_Container_Binding::valid_for(const Chunk_Manager& chunks, glm::vec3 player,
                                       const Block_Entity* expected_primary) const {
    if (!m_active) return true;
    const auto in_reach = [&](glm::ivec3 p) {
        constexpr float radius = 8.f;
        const auto delta = player - (glm::vec3(p) + glm::vec3(.5f));
        return glm::dot(delta, delta) <= radius * radius;
    };
    if (!in_reach(m_anchor) && (!m_peer || !in_reach(*m_peer))) return false;
    if(m_anchor_chunk_instance){
        const auto c=chunks.get_chunk_coords_for_world(m_anchor.x,m_anchor.y,m_anchor.z);
        const auto* chunk=chunks.get_chunk(c.x,c.y,c.z);
        return expected_primary&&expected_primary->type==Block_Entity_Type::Anchor_Vault&&
               chunk&&chunk->get_instance_id()==*m_anchor_chunk_instance&&
               chunks.get_block_world(m_anchor.x,m_anchor.y,m_anchor.z)==Block_Types::Anchor_Vault;
    }
    const auto read = [&](glm::ivec3 p) -> const Block_Entity* {
        const auto c = chunks.get_chunk_coords_for_world(p.x, p.y, p.z);
        if (!chunks.is_chunk_loaded(c.x, c.y, c.z)) return nullptr;
        return chunks.get_block_entity(p.x, p.y, p.z);
    };
    const auto* primary = read(m_anchor);
    if (!primary || primary != expected_primary) return false;
    if (!m_peer) return true;
    const auto* peer = read(*m_peer);
    return peer && peer == m_paired &&
           *m_peer == m_anchor + glm::ivec3(primary->paired_dx, 0, primary->paired_dz);
}
