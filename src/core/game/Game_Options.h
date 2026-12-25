#ifndef OPTICRAFT_GAME_OPTIONS_H
#define OPTICRAFT_GAME_OPTIONS_H

#include "entities/animals/Pack_Caravan.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_World.h"

#include "core/game/Difficulty_Rules.h"
#include <atomic>
#include <iosfwd>
#include <string>
class Minimap;
class Input_Manager;
namespace Audio { class WorldAudio; }

// Значения с диска. Применение к окну, вводу и рендеру остаётся на фронтенде.
struct Game_Options {
    std::atomic<int> difficulty{Difficulty_Rules::normal};
    int pack_caravan_limit{Pack_Caravan::default_limit}; // Adult loaded pack animals per temporary caravan.
    int render_distance{Config::chunk_load_radius}; // single visible radius; Vulkan CPU ring is bounded automatically
    int flora_distance{Config::flora_render_distance_chunks};
    int vertical_distance_setting{0};
    float chunk_fade_seconds{Config::chunk_fade_seconds_default};
    int aa_mode{0};
    float film_grain{0.0f};
    int vignette_level{Config::vignette_level_default};
    bool meshlet_renderer_enabled{false}; // Experimental per-meshlet GPU culling + MDI path.
    int gpu_backend_mode{-1}; // -1 Auto (safe NVIDIA), 0 Fast, 1 Compatibility
    int gui_scale_setting = 0;        // 0 = авто
    bool diagnostic_wal_enabled=false;

    void read(std::istream& file, Audio::WorldAudio& audio, Input_Manager& input, Minimap& minimap);
    void write(std::ostream& file, float volume, float sensitivity, bool meshlet_enabled,
        const std::string& minimap_options) const;
};
#endif
