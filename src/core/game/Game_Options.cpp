#include "core/game/Game_Options.h"

#include "world/chunks/Visual_Render_Distance.h"
#include "hud/Minimap.h"
#include "audio/WorldAudio.h"
#include "input/Input_Manager.h"
#include "utils/text/Localization.h"

#include <algorithm>
#include <charconv>
#include <istream>
#include <ostream>

void Game_Options::read(std::istream& file, Audio::WorldAudio& audio, Input_Manager& input, Minimap& minimap) {
    std::string line;
    // Read removed two-slider settings once, preserving the largest visible
    // distance selected by existing worlds. Only render_distance is saved now.
    int legacy_visual_distance = 0;
    while (std::getline(file, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        try {
            if (key == "audio_volume") audio.setVolume(std::stof(value));
            else if (key == "diagnostic_wal") diagnostic_wal_enabled = value == "1";
            else if (key == "gui_scale") gui_scale_setting = std::clamp(std::stoi(value), 0, 4);
            else if (key == "mouse_sensitivity") input.set_mouse_sensitivity(std::clamp(std::stof(value), 0.05f, 1.0f));
            else if (key == "difficulty") difficulty.store(Difficulty_Rules::clamp(std::stoi(value)),std::memory_order_relaxed);
            else if (key == "pack_caravan_limit") {
                int n=0;
                const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),n);
                if(error==std::errc{}&&end==value.data()+value.size())pack_caravan_limit=Pack_Caravan::clamp_limit(n);
            }
            else if (key == "render_distance") render_distance = Visual_Render_Distance::clamp(std::stoi(value));
            else if (key == "visual_render_distance")
                legacy_visual_distance = Visual_Render_Distance::clamp(std::stoi(value));
            else if (key == "flora_distance") flora_distance = std::clamp(std::stoi(value), 2, Config::flora_render_distance_max);
            else if (key == "vertical_distance") {
                // 0 — авто; иначе не меньше минимума (значение 1 из старых файлов даёт минимум).
                const int v = std::stoi(value);
                vertical_distance_setting = v <= 0 ? 0 : std::clamp(v, Config::vertical_render_min, Config::vertical_render_max);
            }
            else if (key == "chunk_fade") chunk_fade_seconds = std::clamp(std::stof(value), Config::chunk_fade_seconds_min, Config::chunk_fade_seconds_max);
            else if (key == "antialiasing") aa_mode = std::clamp(std::stoi(value), 0, Config::antialiasing_mode_count - 1);
            else if (key == "film_grain") film_grain = std::clamp(std::stof(value), 0.0f, 1.0f);
            else if (key == "vignette") vignette_level = std::clamp(std::stoi(value), 0, Config::vignette_level_count - 1);
            else if (key == "meshlet_renderer") meshlet_renderer_enabled = std::stoi(value) != 0;
            else if (key == "gpu_backend_mode") gpu_backend_mode = std::clamp(std::stoi(value), -1, 1);
            else if (key == "minimap_enabled") minimap.enabled=std::stoi(value)!=0;
            else if (key == "minimap_zoom") minimap.zoom=std::clamp(std::stoi(value),0,2);
            else if (key == "minimap_rotation") minimap.rotating=std::stoi(value)!=0;
            else if (key == "minimap_circle") minimap.circle=std::stoi(value)!=0;
            else if (key == "minimap_grid") minimap.grid=std::stoi(value)!=0;
            else if (key == "minimap_radar") minimap.radar=std::stoi(value)!=0;
            else if (key == "minimap_labels") minimap.world_labels=std::stoi(value)!=0;
            else if (key == "minimap_mode") minimap.mode=static_cast<Minimap::Mode>(std::clamp(std::stoi(value),0,2));
            else if (key.starts_with("minimap_")) minimap.set_option(key.substr(8),value);
            else if (key == "language") Localization::get().set_language(value);
        } catch (...) {}
    }
    if (legacy_visual_distance > 0)
        render_distance = std::max(render_distance, legacy_visual_distance);
}

void Game_Options::write(std::ostream& file, float volume, float sensitivity, bool meshlet_enabled,
                         const std::string& minimap_options) const {
    file << "audio_volume=" << volume << "\n"
         << "diagnostic_wal=" << (diagnostic_wal_enabled ? 1 : 0) << "\n"
         << "gui_scale=" << gui_scale_setting << "\n"
         << "mouse_sensitivity=" << sensitivity << "\n"
         << "difficulty=" << difficulty.load(std::memory_order_relaxed) << "\n"
         << "pack_caravan_limit=" << Pack_Caravan::clamp_limit(pack_caravan_limit) << "\n"
         << "render_distance=" << render_distance << "\n"
         << "flora_distance=" << flora_distance << "\n"
         << "vertical_distance=" << vertical_distance_setting << "\n"
         << "chunk_fade=" << chunk_fade_seconds << "\n"
         << "antialiasing=" << aa_mode << "\n"
         << "film_grain=" << film_grain << "\n"
         << "vignette=" << vignette_level << "\n"
         << "meshlet_renderer=" << (meshlet_enabled ? 1 : 0) << "\n"
         << "gpu_backend_mode=" << gpu_backend_mode << "\n"
         << "language=" << Localization::get().get_language() << "\n";
    file << minimap_options;
}
