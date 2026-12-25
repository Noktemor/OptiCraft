#pragma once
#include "world/blocks/Block_Types.h"
#include "world/combat/Shield_Guard.h"

#include <cstdint>
#include <functional>
#include <glm/vec3.hpp>
#include <string>

class Player;
class Inventory;
class Block_Interaction;
class Chunk_Manager;
class Dropped_Item_Manager;
class Mobs_Update;
namespace Audio { class WorldAudio; }

// Только состояние действия игрока. Рендер, UI и переходы миров не входят
// в модуль. Вызывается владельцем симуляции; в кадр уходит копия Pose.
class Player_Actions {
public:
    struct Input {
        float seconds;
        std::uint64_t tick;
        glm::vec3 eye;
        glm::vec3 forward;
        bool survival;
        bool spectator;
        bool left_pressed;
        bool right_pressed;
        bool right_held;
        unsigned drop_request;
    };
    struct Held {
        Block_Types type;
        int slot;
        bool usable;
        bool milk;
        bool drinking;
        bool projectile;
    };
    struct Actor {
        Player& player;
        Inventory& inventory;
        Dropped_Item_Manager& drops;
        Audio::WorldAudio& audio;
    };
    struct Pose {
        int use_slot;
        Block_Types use_item;
        float bow_charge;
        float drink_fraction;
        float guard_progress;
        bool guard_offhand;
    };

    void drop(const Input& input, Actor actor);
    static Held read_held(const Input& input, const Player& player, const Inventory& inventory);
    bool step_shield(const Input& input, const Held& held, const Inventory& inventory, Block_Interaction& blocks);
    bool step_held_item(const Input& input, const Held& held, Actor actor, Block_Interaction& blocks,
                        bool riding_mob, const std::function<bool(Block_Types, glm::vec3)>& drink_potion);
    bool try_spawn_egg(const Input& input, bool usable, Actor actor, Chunk_Manager& chunks,
                       Mobs_Update& mobs, const std::function<void(const std::string&)>& feedback);
    void step_block_audio(float seconds, Audio::WorldAudio& audio, Block_Interaction& blocks);
    void apply_tool_impulse(const Input& input, Actor actor);
    void advance_impulse(float seconds) noexcept;

    bool attack_available(std::uint64_t tick) const noexcept { return tick >= m_player_next_attack_tick; }
    void start_attack(std::uint64_t tick, double seconds) noexcept;
    const Shield_Guard& shield() const noexcept { return m_shield_guard; }
    Pose capture_pose() const noexcept;
    void interrupt_use() noexcept;
    void reset_shield() noexcept { m_shield_guard.reset(); }
    void disable_shield_by_axe() noexcept {m_shield_guard.disable_by_axe();}
    void advance_shield_tick() noexcept {m_shield_guard.advance_tick();}
    void clear_shield() noexcept {m_shield_guard.clear();}
    void reset_for_world() noexcept;
    void reset_sounds() noexcept;

private:
    Shield_Guard m_shield_guard;
    std::uint64_t m_player_next_attack_tick = 0, m_next_projectile_tick = 0;
    float m_bow_charge = 0.f, m_drink_progress = 0.f;
    int m_use_slot = -1;
    Block_Types m_use_item = Block_Types::Air;
    float m_audio_eat_timer = 0.f, m_audio_mining_timer = 0.f, m_tool_impulse_cooldown = 0.f;
};
