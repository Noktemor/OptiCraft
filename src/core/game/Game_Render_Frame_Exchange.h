#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>

// A single publication boundary for one completed owner step. Subsystems
// retain their own update rates: entities can be tick-old, prepared terrain
// is budgeted, and membership can be unchanged. A graphics reader must not
// acquire those channels separately while the owner builds the next step.
// Only handles are moved here, never meshes, textures or packed voxel data.
template<class GameHandle, class WorldHandle, class EntityHandle, class PreparedHandle>
class Game_Render_Frame_Exchange final {
public:
    struct Snapshot {
        GameHandle game;
        WorldHandle world;
        EntityHandle entities;
        PreparedHandle prepared;
    };
    using Handle = std::shared_ptr<const Snapshot>;

private:
    template<class ChannelHandle>
    [[nodiscard]] static bool compatible(const GameHandle& game, const ChannelHandle& channel) noexcept {
        if (!channel) return true; // Loading, paused and GL-only channels are legal.
        if constexpr (requires { game->world_identity; channel->world_identity; }) {
            if (game->world_identity != channel->world_identity) return false;
        }
        // A channel may intentionally lag the latest player step, but must never
        // describe a *future* tick that has not entered this completed bundle.
        if constexpr (requires { game->simulation_tick; channel->simulation_tick; }) {
            if (channel->simulation_tick > game->simulation_tick) return false;
        }
        if constexpr (requires { game->simulation_tick; channel->simulationTick; }) {
            if (channel->simulationTick > game->simulation_tick) return false;
        }
        return true;
    }
public:

    // Called by the world owner after all step publications (or during an
    // exclusive lifecycle operation). Allocation failure leaves the last
    // complete publication unchanged; the owner handles the exception.
    void publish(GameHandle game, WorldHandle world, EntityHandle entities, PreparedHandle prepared) {
        if (!game || !compatible(game, world) || !compatible(game, entities) ||
            !compatible(game, prepared)) {
            invalidate(); // Never display mixed-world payloads after a partial reload.
            return;
        }
        current_.store(std::make_shared<const Snapshot>(Snapshot{
            std::move(game), std::move(world), std::move(entities), std::move(prepared)}),
            std::memory_order_release);
    }
    [[nodiscard]] Handle acquire() const noexcept {
        return current_.load(std::memory_order_acquire);
    }
    void invalidate() noexcept { current_.store({}, std::memory_order_release); }
private:
    std::atomic<Handle> current_{};
};
