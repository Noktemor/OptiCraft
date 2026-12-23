#pragma once
#include <glm/vec3.hpp>
#include <optional>
#include <cstdint>

class Chunk_Manager;
struct Block_Entity;

// Привязка к живым сущностям мира. Не владеет инвентарём, окном или
// парой сундуков; хранит адреса ячеек и проверяет личность обеих половин.
class World_Container_Binding {
public:
    struct Selection {
        glm::ivec3 anchor;
        Block_Entity* primary;
        Block_Entity* paired;
        std::optional<glm::ivec3> peer;
    };

    static Selection resolve(Chunk_Manager& chunks, glm::ivec3 clicked, Block_Entity& primary);
    void bind(const Selection& selection) noexcept;
    void bind_personal_anchor(glm::ivec3 anchor, std::uint64_t chunk_instance) noexcept;
    void clear() noexcept;
    bool active() const noexcept { return m_active; }
    bool touches(glm::ivec3 cell) const noexcept {
        return m_active && (m_anchor == cell || m_peer == cell);
    }
    bool valid_for(const Chunk_Manager& chunks, glm::vec3 player, const Block_Entity* primary) const;
    const glm::ivec3& anchor() const noexcept { return m_anchor; }
    Block_Entity* paired() const noexcept { return m_paired; }

private:
    glm::ivec3 m_anchor{};
    std::optional<glm::ivec3> m_peer;
    Block_Entity* m_paired = nullptr; // не разыменовывается до проверки резидентности
    std::optional<std::uint64_t> m_anchor_chunk_instance;
    bool m_active = false;
};
