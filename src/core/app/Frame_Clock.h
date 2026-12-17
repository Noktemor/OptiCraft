#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>

// Время кадра и время симуляции намеренно разные: автосейв виден в замерах,
// но не превращается в долг тиков. Никаких обращений к GLFW или Game.
class Frame_Clock {
public:
    struct Step { double elapsed_for_simulation; float delta; };
    struct Stats {
        float fps = 0.f;
        float raw_ms = 0.f;
        float min_ms = 0.f, avg_ms = 0.f, max_ms = 0.f;
        float update_ms = 0.f, render_ms = 0.f;
    };

    void rebase(double now) noexcept { m_previous = now; }
    Step begin(double now, double excluded_pause) noexcept {
        const double wall = std::max(0., now - m_previous);
        m_previous = now;
        const double elapsed = std::max(0., wall - excluded_pause);
        const float wall_seconds = static_cast<float>(wall);
        m_stats.raw_ms = wall_seconds * 1000.f;
        if (m_frames == 0) m_min = m_max = m_stats.raw_ms;
        else {
            m_min = std::min(m_min, m_stats.raw_ms);
            m_max = std::max(m_max, m_stats.raw_ms);
        }
        m_sum += m_stats.raw_ms;
        ++m_frames;
        m_timer += wall_seconds;
        return {elapsed, std::clamp(static_cast<float>(elapsed), 0.f, .1f)};
    }
    bool report_ready() const noexcept { return m_timer >= 1.f; }
    // Vulkan считает фактически предъявленные кадры, а не проходы цикла.
    void finish_window(std::optional<std::uint64_t> presented = std::nullopt) noexcept {
        if (!report_ready()) return;
        m_stats.fps = static_cast<float>(m_frames) / m_timer;
        if (presented) {
            m_stats.fps = static_cast<float>(*presented - m_last_presented) / m_timer;
            m_last_presented = *presented;
        }
        m_stats.min_ms = m_min;
        m_stats.avg_ms = m_sum / static_cast<float>(m_frames);
        m_stats.max_ms = m_max;
        m_sum = m_timer = 0.f;
        m_frames = 0;
    }
    void set_update_ms(float ms) noexcept { m_stats.update_ms = ms; }
    void set_render_ms(float ms) noexcept { m_stats.render_ms = ms; }
    const Stats& stats() const noexcept { return m_stats; }

private:
    double m_previous = 0.;
    std::uint64_t m_last_presented = 0;
    float m_timer = 0.f, m_min = 0.f, m_max = 0.f, m_sum = 0.f;
    unsigned m_frames = 0;
    Stats m_stats;
};
