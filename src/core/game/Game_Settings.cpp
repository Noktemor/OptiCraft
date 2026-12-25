#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/text/Localization.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <string_view>
#include <utility>

namespace {
constexpr const char* k_options_path = "options.txt";
}

void Game::load_options() {
    std::ifstream file(k_options_path);
    m_options.read(file, m_audio, *m_input_ptr, m_minimap);
    m_active_difficulty.store(m_options.difficulty.load(std::memory_order_relaxed),std::memory_order_relaxed);
    Hud::set_gui_scale_setting(m_options.gui_scale_setting);
    if (m_window_ptr->has_opengl()) apply_opengl_options();
    apply_graphics_settings();
}

void Game::apply_opengl_options() {
    m_renderer_ptr->set_gpu_compatibility_mode(m_options.gpu_backend_mode < 0
        ? m_renderer_ptr->is_gpu_compatibility_recommended() : m_options.gpu_backend_mode == 1);
    m_renderer_ptr->set_flora_render_distance(m_options.flora_distance);
    m_renderer_ptr->set_render_distance(m_options.render_distance);
    m_renderer_ptr->set_meshlet_renderer_enabled(m_options.meshlet_renderer_enabled);
    m_options.meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    OC_PLOT("Meshlet renderer enabled", m_options.meshlet_renderer_enabled ? 1 : 0);
}

void Game::save_options() const {
    std::ostringstream out;m_minimap.write_options(out);
    save_options_with_minimap(out.str());
}

void Game::save_options_with_minimap(const std::string& options) const {
    std::ofstream file(k_options_path, std::ios::trunc);
    if (!file) return;
    m_options.write(file, m_audio.volume(), m_input_ptr->get_mouse_sensitivity(),
        get_meshlet_renderer_enabled(), options);
}

int Game::get_effective_vertical_distance() const {
    if (m_options.vertical_distance_setting > 0) return m_options.vertical_distance_setting;
    return Config::auto_vertical_render_distance(get_effective_visual_distance());
}

void Game::apply_vertical_distance() {
    if (m_chunk_manager_ptr) m_chunk_manager_ptr->set_vertical_radius(get_effective_vertical_distance());
}

bool Game::supports_post_settings()const noexcept{
    return !m_window_ptr||!m_window_ptr->is_vulkan()||m_vulkan_post_capable;
}

void Game::apply_graphics_settings() {
    if (m_renderer_ptr) {
        m_renderer_ptr->set_chunk_fade_seconds(m_options.chunk_fade_seconds);
        m_renderer_ptr->set_post_processing(m_options.aa_mode, m_options.film_grain);
    }
    if (m_hud_ptr) {
        const float strengths[Config::vignette_level_count] = {0.0f, 0.15f, 0.3f, 0.5f};
        m_hud_ptr->set_vignette_strength(strengths[std::clamp(m_options.vignette_level, 0, Config::vignette_level_count - 1)]);
    }
    apply_vertical_distance();
}

void Game::set_vertical_distance_setting(int value) {
    m_options.vertical_distance_setting = value <= 0 ? 0 : std::clamp(value, Config::vertical_render_min, Config::vertical_render_max);
    apply_vertical_distance();
}

void Game::set_chunk_fade_seconds(float seconds) {
    m_options.chunk_fade_seconds = std::clamp(seconds, Config::chunk_fade_seconds_min, Config::chunk_fade_seconds_max);
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_surface_proxy_fade_allowed(m_options.chunk_fade_seconds<=0.f);
    if (m_renderer_ptr) m_renderer_ptr->set_chunk_fade_seconds(m_options.chunk_fade_seconds);
}

void Game::set_aa_mode(int mode) {
    m_options.aa_mode = std::clamp(mode, 0, Config::antialiasing_mode_count - 1);
    if (m_renderer_ptr) m_renderer_ptr->set_post_processing(m_options.aa_mode, m_options.film_grain);
}

void Game::set_film_grain(float value) {
    m_options.film_grain = std::clamp(value, 0.0f, 1.0f);
    if (m_renderer_ptr) m_renderer_ptr->set_post_processing(m_options.aa_mode, m_options.film_grain);
}

void Game::set_vignette_level(int level) {
    m_options.vignette_level = std::clamp(level, 0, Config::vignette_level_count - 1);
    apply_graphics_settings();
}

bool Game::is_vulkan_renderer() const {
    return m_window_ptr && m_window_ptr->is_vulkan();
}

bool Game::is_meshlet_renderer_available() const {
    return m_renderer_ptr && m_renderer_ptr->is_meshlet_renderer_available();
}

void Game::set_gpu_backend_mode(int mode) {
    m_options.gpu_backend_mode = std::clamp(mode, -1, 1);
    if (m_renderer_ptr) {
        const bool compatibility = m_options.gpu_backend_mode < 0
            ? m_renderer_ptr->is_gpu_compatibility_recommended() : m_options.gpu_backend_mode == 1;
        m_renderer_ptr->set_gpu_compatibility_mode(compatibility);
        m_options.meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    }
    save_options();
}

void Game::set_meshlet_renderer_enabled(bool enabled) {
    if (!m_renderer_ptr || !m_renderer_ptr->is_meshlet_renderer_available()) {
        m_options.meshlet_renderer_enabled = false;
    } else {
        m_renderer_ptr->set_meshlet_renderer_enabled(enabled);
        m_options.meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    }
    OC_PLOT("Meshlet renderer enabled", m_options.meshlet_renderer_enabled ? 1 : 0);
    save_options();
}

int Game::get_effective_visual_distance() const {
    return Visual_Render_Distance::clamp(m_options.render_distance);
}

int Game::get_cpu_interaction_radius() const {
    // Vulkan renders the far ring via resident GPU sources, but only nearby
    // CPU chunks participate in interaction, simulation and normal save IO.
    return Visual_Render_Distance::interactive(m_options.render_distance,is_vulkan_renderer());
}

void Game::apply_render_distances() {
    const int visible = get_effective_visual_distance();
    if (m_chunk_manager_ptr) {
        m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
        m_chunk_manager_ptr->set_load_radius(visible);
    }
    if (m_renderer_ptr) m_renderer_ptr->set_render_distance(visible);
    if (m_camera_ptr) m_camera_ptr->set_far_clip(Visual_Render_Distance::projection_far(visible));
    apply_vertical_distance();
}

void Game::set_render_distance(int chunks) {
    m_options.render_distance = Visual_Render_Distance::clamp(chunks);
    apply_render_distances();
}

void Game::set_flora_distance(int chunks) {
    m_options.flora_distance = std::clamp(chunks, 2, Config::flora_render_distance_max);
    if (m_renderer_ptr) m_renderer_ptr->set_flora_render_distance(m_options.flora_distance);
}

void Game::set_mouse_sensitivity(float value) {
    m_input_ptr->set_mouse_sensitivity(std::clamp(value, 0.05f, 1.0f));
}

void Game::cycle_language() {
    Localization& loc = Localization::get();
    const std::vector<std::string>& languages = loc.get_available_languages();
    if (languages.empty()) return;
    const auto it = std::find(languages.begin(), languages.end(), loc.get_language());
    const size_t next = it == languages.end() ? 0 : (static_cast<size_t>(it - languages.begin()) + 1) % languages.size();
    loc.set_language(languages[next]);
}

void Game::set_gui_scale_setting(int value) {
    m_options.gui_scale_setting = std::clamp(value, 0, 4);
    Hud::set_gui_scale_setting(m_options.gui_scale_setting);
}
