#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

// Renderer-facing values only. The membership vector contains no borrowed
// pointers to world-owned storage; GL mesh versions use immutable shared
// ownership. On unchanged Vulkan chunk-set
// epochs it is retained by shared ownership, avoiding O(resident chunks) copies
// at each tick. Only the world owner may publish or invalidate.
template<class Resident, class PointLight>
class Game_World_Frame_Exchange final {
public:
    using Residents = std::vector<Resident>;
    using ResidentHandle = std::shared_ptr<const Residents>;
    struct Snapshot {
        std::uint64_t simulation_tick = 0;
        std::uint64_t world_generation = 0;
        std::uint64_t world_identity = 0;
        std::uint64_t chunk_set_epoch = 0;
        std::uint64_t gl_cache_revision = 0;
        std::uint64_t vk_feed_revision = 0;
        ResidentHandle residents;
        std::vector<PointLight> local_lights;
    };
    using Handle = std::shared_ptr<const Snapshot>;

    Game_World_Frame_Exchange() = default;
    Game_World_Frame_Exchange(const Game_World_Frame_Exchange&) = delete;
    Game_World_Frame_Exchange& operator=(const Game_World_Frame_Exchange&) = delete;

    void publish(std::uint64_t tick, std::uint64_t epoch,
                 ResidentHandle residents, std::vector<PointLight> lights,
                 std::uint64_t gl_cache_revision = 0, std::uint64_t vk_feed_revision = 0,
                 std::uint64_t world_identity = 0) {
        Snapshot s;
        s.simulation_tick = tick;
        s.world_generation = generation_;
        s.world_identity = world_identity;
        s.chunk_set_epoch = epoch;
        s.gl_cache_revision = gl_cache_revision;
        s.vk_feed_revision = vk_feed_revision;
        s.residents = std::move(residents);
        s.local_lights = std::move(lights);
        current_.store(std::make_shared<const Snapshot>(std::move(s)),
                       std::memory_order_release);
    }

    [[nodiscard]] Handle acquire() const noexcept {
        return current_.load(std::memory_order_acquire);
    }

    // Old readers own their snapshots. World switches cannot destroy them.
    void invalidate() noexcept {
        ++generation_;
        current_.store({}, std::memory_order_release);
    }

private:
    std::uint64_t generation_ = 0; // writer-owned
    std::atomic<Handle> current_{};
};
