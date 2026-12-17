#pragma once

#include <algorithm>
#include <glm/glm.hpp>

// Simulation-owned exposure; the renderer receives only a value snapshot.
namespace Solar_Afterimage {
inline constexpr float duration = 10.f;
inline constexpr float flash_hold = .18f;
inline constexpr float flash_fade = .45f;
struct Visual {
    glm::vec2 center{.5f}; // Normalized screen coordinates, Y down; fixed on the retina.
    float strength = 0.f, flash = 0.f, radius = .065f;
};
struct State {
    float remaining = 0.f, exposure = 0.f, peak = 0.f;
    float flash_remaining = 0.f;
    glm::vec2 center{.5f};
    float radius = .065f;

    void advance(float dt) {
        dt = std::max(dt, 0.f);
        remaining = std::max(0.f, remaining - dt);
        flash_remaining = std::max(0.f, flash_remaining - dt);
    }
    void look(float dt, float brightness, glm::vec2 screen_center) {
        brightness = std::clamp(brightness, 0.f, 1.f);
        exposure = std::clamp(exposure + dt * (brightness > 0.f ? brightness / 1.5f : -1.f), 0.f, 1.f);
        // A glance leaves a faint mark; sustained staring reaches full exposure.
        if (brightness <= 0.f || exposure < .08f || flash_remaining > 0.f ||
            (remaining > 0.f && radius > .1f)) return;
        peak = std::max(visual().strength, exposure);
        remaining = duration;
        center = glm::clamp(screen_center, glm::vec2(0.f), glm::vec2(1.f));
        radius = .065f;
    }
    void blast(glm::vec2 screen_center) {
        flash_remaining = flash_hold + flash_fade;
        remaining = duration + flash_remaining;
        peak = 1.f;
        center = glm::clamp(screen_center, glm::vec2(.15f), glm::vec2(.85f));
        radius = .24f;
    }
    Visual visual() const {
        float fade = std::clamp(remaining / duration, 0.f, 1.f);
        fade = fade * fade * (3.f - 2.f * fade);
        return {center, peak * fade, std::clamp(flash_remaining / flash_fade, 0.f, 1.f), radius};
    }
};
}
