#ifndef OPTICRAFT_GAME_ENTITY_FRAME_EXCHANGE_H
#define OPTICRAFT_GAME_ENTITY_FRAME_EXCHANGE_H

#include "mobs/Mob_Name_Tag.h"
#include <atomic>
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <cstdint>
#include <memory>
#include <new>
#include <cstddef>
#include <utility>
#include <vector>

// Transient render identity: copies are new instances, moves retain identity.
// Only the owning simulation thread calls get(); no live pointer crosses the frame.
class Entity_Visual_Id {
public:
    Entity_Visual_Id() = default;
    Entity_Visual_Id(const Entity_Visual_Id&) noexcept {}
    Entity_Visual_Id& operator=(const Entity_Visual_Id& other) noexcept {
        if (this != &other) value_ = 0;
        return *this;
    }
    Entity_Visual_Id(Entity_Visual_Id&& other) noexcept : value_(std::exchange(other.value_,0)) {}
    Entity_Visual_Id& operator=(Entity_Visual_Id&& other) noexcept {
        if (this != &other) value_ = std::exchange(other.value_,0);
        return *this;
    }
    [[nodiscard]] std::uint64_t assigned() const noexcept {return value_;}
    [[nodiscard]] std::uint64_t get() const noexcept {
        if (!value_) value_ = next_.fetch_add(1,std::memory_order_relaxed);
        return value_;
    }
private:
    inline static std::atomic<std::uint64_t> next_{1};
    mutable std::uint64_t value_ = 0;
};

struct Entity_Visual_Motion {
    std::uint64_t id = 0;
    std::array<float,3> position{}, previous_offset{};
    bool matched = false;
    [[nodiscard]] std::array<float,3> offset_at(float alpha) const noexcept {
        if (!matched || !std::isfinite(alpha) || alpha >= 1.f) return {};
        const float k = 1.f-std::clamp(alpha,0.f,1.f);
        return {previous_offset[0]*k,previous_offset[1]*k,previous_offset[2]*k};
    }
};

// Values only. The owning simulation thread publishes one coherent revision at
// the end of the entity/minimap update; render threads retain immutable handles.
// No Mob, Chunk, manager or other mutable world pointer may cross.
// GL draws may retain a shared model asset; its GL lifetime is graphics-owned.
// This template keeps heavy gameplay headers out of the exchange itself.
template<class Marker, class BossBar, class DroppedVisual,
         class MobDraw = std::nullptr_t, class MobEffect = std::nullptr_t,
         class CopperWire = std::nullptr_t, class GLDraw = std::nullptr_t>
class Game_Entity_Frame_Exchange final {
public:
    using Clock = std::chrono::steady_clock;
    struct Snapshot {
        Clock::time_point motion_sample_time{};
        double motion_seconds = 0.0;
        [[nodiscard]] float motion_alpha_at(Clock::time_point now) const noexcept {
            if (!(motion_seconds > 0.0) || !std::isfinite(motion_seconds)) return 1.f;
            const double elapsed = std::chrono::duration<double>(now-motion_sample_time).count();
            return static_cast<float>(std::clamp(elapsed/motion_seconds,0.0,1.0));
        }
        std::uint64_t simulation_tick = 0;
        std::uint64_t world_generation = 0;
        std::uint64_t world_identity = 0;
        std::vector<Marker> markers;
        std::vector<BossBar> boss_bars;
        std::optional<Mob_Name_Tag::Label> mob_name_label;
        DroppedVisual dropped_items;
        std::vector<MobDraw> mob_draws;
        std::vector<MobEffect> mob_effects;
        std::vector<CopperWire> copper_wires;
        bool camera_underwater = false;
        std::vector<GLDraw> gl_mob_draws;
    };
    using Handle = std::shared_ptr<const Snapshot>;
    Game_Entity_Frame_Exchange() = default;
    Game_Entity_Frame_Exchange(const Game_Entity_Frame_Exchange&) = delete;
    Game_Entity_Frame_Exchange& operator=(const Game_Entity_Frame_Exchange&) = delete;

    // Atomic publication of HUD, items, skeletal poses and world overlay
    // values from the same completed tick; no mixed revisions are observable.
    void publish(std::uint64_t tick, std::vector<Marker> markers,
                 std::vector<BossBar> bosses, DroppedVisual dropped,
                 std::vector<MobDraw> mob_draws, std::vector<MobEffect> mob_effects,
                 std::vector<CopperWire> copper_wires, bool camera_underwater,
                 std::vector<GLDraw> gl_mob_draws = {},
                 std::uint64_t world_identity = 0, double motion_seconds = 0.0,
                 Clock::time_point sample_time = Clock::now(),
                 std::optional<Mob_Name_Tag::Label> mob_name_label = {}) {
        Snapshot data;
        data.simulation_tick = tick;
        data.world_generation = m_generation;
        data.world_identity = world_identity;
        data.markers = std::move(markers);
        data.boss_bars = std::move(bosses);
        data.mob_name_label=std::move(mob_name_label);
        data.dropped_items = std::move(dropped);
        data.mob_draws = std::move(mob_draws);
        data.mob_effects = std::move(mob_effects);
        data.copper_wires = std::move(copper_wires);
        data.camera_underwater = camera_underwater;
        data.gl_mob_draws = std::move(gl_mob_draws);
        if (motion_seconds > 0.0 && std::isfinite(motion_seconds)) {
            const auto previous = acquire();
            if (previous && previous->world_identity == world_identity &&
                previous->world_generation == m_generation && tick > previous->simulation_tick &&
                tick-previous->simulation_tick == 1) {
                match_motion(data.mob_draws,previous->mob_draws);
                match_motion(data.gl_mob_draws,previous->gl_mob_draws);
                if constexpr (requires { data.dropped_items.items; })
                    match_motion(data.dropped_items.items,previous->dropped_items.items);
                data.motion_seconds = motion_seconds;
                data.motion_sample_time = sample_time;
            }
        }
        m_current.store(std::make_shared<const Snapshot>(std::move(data)),
                        std::memory_order_release);
    }

    // Compatibility for callers which do not capture world overlays.
    void publish(std::uint64_t tick, std::vector<Marker> markers,
                 std::vector<BossBar> bosses, DroppedVisual dropped,
                 std::vector<MobDraw> draws, std::vector<MobEffect> effects) {
        publish(tick,std::move(markers),std::move(bosses),std::move(dropped),
                std::move(draws),std::move(effects),{},false);
    }

    // Compatibility for non-Vulkan producers and existing callers.
    void publish(std::uint64_t tick, std::vector<Marker> markers,
                 std::vector<BossBar> bosses, DroppedVisual dropped) {
        publish(tick,std::move(markers),std::move(bosses),std::move(dropped),{},{});
    }

    [[nodiscard]] Handle acquire() const noexcept {
        return m_current.load(std::memory_order_acquire);
    }

    // Single writer; old in-flight readers retain their old generation.
    void invalidate() noexcept {
        ++m_generation;
        m_current.store(nullptr, std::memory_order_release);
    }

private:
    template<class Range>
    static void match_motion(Range& current,const Range& previous) {
        using Draw = typename Range::value_type;
        if constexpr (requires (Draw d) { d.motion; }) {
            // Key by identity, never vector index or object address. A shared
            // visual model may emit multiple draws (e.g. several cargo chests);
            // ambiguous IDs must snap, not interpolate between different parts.
            for (auto& draw : current) {
                draw.motion.matched = false;
                draw.motion.previous_offset = {};
                if constexpr (requires { draw.previous_animation; draw.animation; draw.interpolate_skeleton; }) {
                    draw.previous_animation.reset();
                    draw.interpolate_skeleton=false;
                }
                if constexpr (requires { draw.previous_visual_time; draw.visual_time; })
                    draw.previous_visual_time = draw.visual_time;
            }
            if (current.empty() || previous.empty()) return;
            struct Entry { const Draw* old = nullptr; Draw* used = nullptr; };
            std::unordered_map<std::uint64_t,Entry> by_id;
            // Interpolation is optional: do not fail an entire simulation tick
            // when allocating this transient lookup under RAM pressure.
            try {
                by_id.reserve(previous.size());
                for (const auto& draw : previous) {
                    if (!draw.motion.id) continue;
                    const auto [it,inserted] = by_id.try_emplace(draw.motion.id,Entry{&draw,nullptr});
                    if (!inserted) it->second.old = nullptr;
                }
            } catch (const std::bad_alloc&) { return; }
            for (auto& draw : current) {
                const auto it = by_id.find(draw.motion.id);
                if (it == by_id.end()) continue;
                auto& e = it->second;
                if (e.used) { e.used->motion.matched = false; e.old = nullptr; continue; }
                e.used = &draw;
                if (!e.old) continue;
                if constexpr (requires { draw.asset; }) { if (draw.asset != e.old->asset) continue; }
                if constexpr (requires { draw.model; }) { if (draw.model != e.old->model) continue; }
                if constexpr (requires { draw.same_motion_kind(*e.old); }) {
                    if (!draw.same_motion_kind(*e.old)) continue;
                }
                std::array<float,3> offset{};
                float distance_squared=0.f;
                for (std::size_t i=0;i<3;++i) {
                    offset[i]=e.old->motion.position[i]-draw.motion.position[i];
                    distance_squared+=offset[i]*offset[i];
                }
                // Large jumps, invalid coordinates and teleports are not paths.
                if (!std::isfinite(distance_squared) || distance_squared > 64.f) continue;
                draw.motion.previous_offset=offset;
                draw.motion.matched=true;
                if constexpr (requires { draw.previous_animation; draw.animation; draw.interpolate_skeleton; }) {
                    if (draw.animation && e.old->animation) {
                        draw.previous_animation=e.old->animation;
                        draw.interpolate_skeleton=draw.animation->rig &&
                            draw.animation->rig==draw.previous_animation->rig &&
                            draw.animation->joints!=draw.previous_animation->joints;
                    }
                }
                if constexpr (requires { draw.previous_visual_time; draw.visual_time; })
                    draw.previous_visual_time=e.old->visual_time;
            }
        }
    }
    std::uint64_t m_generation = 0; // writer owned, never read by consumers
    std::atomic<Handle> m_current{};
};

#endif // OPTICRAFT_GAME_ENTITY_FRAME_EXCHANGE_H
