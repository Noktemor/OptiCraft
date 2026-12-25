#include "core/game/Thunderstorm.h"
#include "world/blocks/Torch_Flame.h"
#include "world/structures/Beacon_Beam.h"
#include "rendering/weather/Rain_Visual.h"
#include "rendering/Cave_Dust.h"
#include "rendering/Cave_Drips.h"
#include "rendering/Crown_Flecks.h"
#include "rendering/Shore_Fireflies.h"
#include "rendering/weather/Wet_Surface.h"
#include "world/chunks/Orgasm_Far_Saved.h"
#ifndef OPTICRAFT_GAME_FRAME_EXCHANGE_H
#define OPTICRAFT_GAME_FRAME_EXCHANGE_H

#include <array>
#include <chrono>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <memory>
#include "world/chunks/Orgasm_Visual_Surface.h"
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <utility>
#include <span>
#include <algorithm>
#include <optional>
#include <glm/gtc/matrix_transform.hpp>
#include "entities/player/Camera.h"
#include "entities/effects/Festival_Light.h"
#include "hud/Hud_Inventory_Slot.h"
#include "hud/Crypt_Tracker.h"
#include "hud/Crypt_Menu.h"
#include "world/transport/Rail_Cart_Visual.h"
#include "mobs/Animal_Lead.h"
#include "world/blocks/Sign_Text.h"
#include "world/decoration/Armor_Stand_Visual.h"
#include "rendering/Chest_Lid_Visual.h"
#include "rendering/Horse_Barding_Visual.h"
#include "world/decoration/Item_Frame_Visual.h"
#include "world/decoration/Wall_Map_Visual.h"
#include "hud/Minimap.h"
#include "physics/Raycast.h"
#include "rendering/Solar_Afterimage.h"
#include "entities/effects/Status_Effect_Types.h"

// A small immutable boundary between the simulation's mutable player state
// and the frame consumer. The simulation thread is the sole publisher;
// renderers may retain a Handle across subsequent publications or world resets.
// No world/chunk pointers may be stored here.
struct Game_Player_Frame_Status {
    bool alive = false, invisible = false, flying = false, gliding = false;
    bool survival = false, spectator = false, pumpkin_mask = false;
    int health = 0, max_health = 0, food = 0, max_food = 0;
    unsigned absorption=0, burn_ticks=0;
    float air = 0, max_air = 0, night_vision_floor = 0;
    int xp_level = 0;
    float xp_progress = 0;
    float horse_jump_charge = -1.f; // negative when not mounted on a tamed equine
    std::uint16_t selected_block = 0, use_item = 0;
    int selected_index = 0, use_slot = -1;
    float bow_charge = 0, drink_progress = 0;
    std::array<Effect_Slot, status_effect_count> effect_slots{};
    std::size_t effect_count = 0;

    void capture_effects(std::span<const Effect_Slot> source,bool strength=false,bool fire_resistant=false) noexcept {
        effect_count = std::min(source.size(), effect_slots.size());
        std::copy_n(source.begin(), effect_count, effect_slots.begin());
        if (strength&&effect_count<effect_slots.size()&&
            std::none_of(effect_slots.begin(),effect_slots.begin()+effect_count,[](const auto& slot){
                return slot.effect==Status_Effect::Strength;
            }))
            effect_slots[effect_count++]={Status_Effect::Strength,-1.f,0};
        if (fire_resistant) {
            const auto end=effect_slots.begin()+effect_count;
            const auto fire=std::find_if(effect_slots.begin(),end,[](const auto& slot) {
                return slot.effect==Status_Effect::Fire_Resistance;
            });
            if (fire!=end) fire->remaining=-1.f;
            else if (effect_count<effect_slots.size())
                effect_slots[effect_count++]={Status_Effect::Fire_Resistance,-1.f,0};
        }
    }
    [[nodiscard]] std::span<const Effect_Slot> effects() const noexcept {
        return {effect_slots.data(), effect_count};
    }
    [[nodiscard]] bool show_body() const noexcept { return alive && !invisible; }
};

// All values are owned by the frame; no mutable gameplay objects are retained.
struct Game_Environment_Frame {
    float lightning_flash=0.f;
    Solar_Afterimage::Visual solar_afterimage;
    glm::vec3 sky_color{0}, sun_direction{0}, moon_direction{0};
    glm::vec4 water_fog{0}; // display RGB + visibility distance; 0 = air, negative = other liquid
    float ambient = 1, daylight = 1, moon_illumination = 0;
    float sun_darkness = 0, moon_darkness = 0, cloudiness = .18f, time = 0;
    bool overworld = true, nether = false, end = false;
    int dimension_id = 0, visual_distance = 0, cpu_radius = 0;
};
struct Game_Target_Frame {
    Raycast_Hit hit{};
    std::optional<int> copper_signal;
    float eat_progress = 0, break_progress = 0;
};
struct Player_Model_Frame;
struct Game_Ui_Frame;
struct Game_Frame_View {
    std::array<Chest_Lid_Visual::Pose,4> chest_lids{};
    size_t chest_lid_count=0;
    std::shared_ptr<const Player_Model_Frame> player_model;
    std::shared_ptr<const Game_Ui_Frame> ui;
    std::shared_ptr<const Chunk_Residency::SurfaceFrame> surface_preview;
    std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> far_horizon;
    std::shared_ptr<const Chunk_Residency::Far_Saved_Frame> far_saved;
    Chunk_Residency::Far_Horizon_Window far_horizon_window;
    std::size_t chunks_loaded = 0;
    bool command_world_ready=false; // debug command-file hook
    std::array<float, 3> visual_feet{};
    float visual_eye_height = 0.0f;
    // The owner supplies a bounded interval; the renderer advances only inside
    // the two already completed poses, never predicts a future physics tick.
    using Clock = std::chrono::steady_clock;
    Clock::time_point visual_sample_time{};
    double visual_remaining_seconds = 0.0;
    float logical_eye_height = 0.0f;
    std::array<float, 3> logical_eye{};
    std::array<float, 3> logical_feet{};
    Game_Player_Frame_Status player{};
    std::array<float, 3> front{};
    std::array<float, 3> up{};
    std::array<float, 3> right{};
    float fov = 70, near_clip = .1f, far_clip = 1000;
    Game_Environment_Frame environment{};
    Game_Target_Frame target{};
    std::optional<Crypt_Tracker> crypt_tracker;
    struct Fish_Visual { glm::vec3 bobber; float bite_fraction; bool offhand; };
    std::optional<Fish_Visual> fishing;
    std::shared_ptr<const Crypt_Menu> crypt_menu;
    std::uint64_t crypt_menu_generation=0;
    std::array<Hud_Inventory_Slot, 9> hotbar{};
    Hud_Inventory_Slot offhand{};
    float guard_progress=0.f;
    std::vector<Rail_Cart_Visual> rail_carts, row_boats;
    std::vector<Animal_Lead::Visual> leads;
    std::vector<Horse_Barding_Visual::Pose> horse_barding;
    std::vector<Armor_Stand_Visual> armor_stands;
    std::vector<Item_Frame_Visual> item_frames;
    std::vector<Wall_Map_Visual::Tile_Ptr> wall_map_tiles;
    std::vector<Sign_Text::Visual> sign_text;
    std::vector<Beacon_Beam::Segment> active_beacons;
    std::vector<Torch_Flame::Emitter> torch_flames;
    Festival_Light::Frame festival_lights;
    std::optional<Thunderstorm::Visual> lightning;
    Cave_Dust::Frame cave_dust;
    Cave_Drips::Frame cave_drips;
    Crown_Flecks::Frame crown_flecks;
    Shore_Fireflies::Frame shore_fireflies;
    std::vector<Rain_Visual::Column> rain_columns;
    Wet_Surface::Frame wet_surface;
    bool guard_offhand=false;
    bool minimap_allowed = false;
    std::uint64_t minimap_panel_generation = 0;
    std::shared_ptr<const Minimap::Presentation> minimap;
    std::uint64_t simulation_tick = 0;
    std::uint64_t world_generation = 0;
    std::uint64_t world_identity = 0;

    [[nodiscard]] static glm::vec3 vector3(const std::array<float,3>& v) noexcept {
        return {v[0],v[1],v[2]};
    }
    [[nodiscard]] Player_Visual_Pose visual_pose_at(Clock::time_point now) const noexcept {
        const Player_Visual_Pose captured{vector3(visual_feet), visual_eye_height};
        if (!(visual_remaining_seconds > 0.0) || !std::isfinite(visual_remaining_seconds)) return captured;
        const double elapsed = std::chrono::duration<double>(now - visual_sample_time).count();
        if (elapsed <= 0.0) return captured;
        const Player_Visual_Pose completed{vector3(logical_feet), logical_eye_height};
        if (elapsed >= visual_remaining_seconds) return completed;
        return captured.interpolate(completed, static_cast<float>(elapsed / visual_remaining_seconds));
    }
    [[nodiscard]] glm::mat4 view_matrix(glm::vec3 eye) const {
        return glm::lookAt(eye,eye+vector3(front),vector3(up));
    }
    [[nodiscard]] glm::mat4 projection_matrix(float aspect) const {
        return glm::perspective(glm::radians(fov),aspect,near_clip,far_clip);
    }
};

class Game_Frame_Exchange final {
public:
    using Handle = std::shared_ptr<const Game_Frame_View>;
    Game_Frame_Exchange() = default;
    Game_Frame_Exchange(const Game_Frame_Exchange&) = delete;
    Game_Frame_Exchange& operator=(const Game_Frame_Exchange&) = delete;

    void publish(Game_Frame_View state) {
        // Only the owning simulation thread publishes or invalidates snapshots.
        state.world_generation = m_generation;
        auto immutable = std::make_shared<const Game_Frame_View>(std::move(state));
        m_current.store(std::move(immutable), std::memory_order_release);
    }

    [[nodiscard]] Handle acquire() const noexcept {
        return m_current.load(std::memory_order_acquire);
    }

    void invalidate() noexcept {
        // Invalidating does not destroy snapshots held by an in-flight renderer.
        ++m_generation;
        m_current.store(nullptr, std::memory_order_release);
    }

private:
    // m_generation is owned by the single writer, not read by render threads.
    std::uint64_t m_generation = 0;
    std::atomic<Handle> m_current{};
};

#endif // OPTICRAFT_GAME_FRAME_EXCHANGE_H
