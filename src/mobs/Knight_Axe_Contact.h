#pragma once

#include "Opti_Anim_Sweep.hpp"
#include <array>
#include <cmath>
#include <cstdint>

namespace Knight_Axe_Contact {

// Время задаётся в секундах клипа, не в секундах логики ИИ.
// У двойного взмаха два независимых окна, у Spin один оборот лезвия.
struct Window { float begin, end; };
struct Profile {
    std::array<Window, 2> windows;
    unsigned count;
};
inline constexpr Profile swipe{{{{.27f, .55f}, {}}}, 1};
inline constexpr Profile double_swipe{{{{.26f, .52f}, {.87f, 1.18f}}}, 2};
inline constexpr Profile spin{{{{.08f, 1.72f}, {}}}, 1};
inline constexpr Profile rage{{{{.49f, .83f}, {}}}, 1};

struct Blade_Point { oa::Vec3 local; float radius; };
// Центры и радиусы в пространстве Prop_Axe. Покрываем рубящую часть,
// а не весь проп: касание древком и кистью не считается ударом.
inline constexpr std::array<Blade_Point, 5> blade{{
    {{-.38f,-1.13f,.17f},.085f}, {{-.26f,-1.24f,.22f},.095f},
    {{-.14f,-1.20f,.26f},.095f}, {{-.27f,-1.04f,.22f},.108f},
    {{-.16f, -.94f,.26f},.088f}
}};
inline constexpr std::size_t sample_count = 5;
using Probe_Path = std::array<oa::Probe_Sample, sample_count>;
using Blade_Paths = std::array<Probe_Path, blade.size()>;

// Точка считается попаданием только после проверки преград. Промах или
// заблокированная проба не расходует окно: следующая проба ещё может коснуться.
template<class Clear>
unsigned hits(const Profile& profile, float clip_begin, float clip_end, float dt,
              const Blade_Paths& paths, float scale, const oa::Translating_Box& target,
              unsigned recorded, Clear&& clear) {
    if (!(std::isfinite(dt) && dt > 0 && std::isfinite(scale) && scale > 0 &&
          std::isfinite(clip_begin) && std::isfinite(clip_end) && clip_end > clip_begin)) return 0;
    unsigned result = 0;
    for (unsigned i = 0; i < profile.count; ++i) {
        if (recorded & (1u << i)) continue;
        const auto window = profile.windows[i];
        const float first = std::max(clip_begin, window.begin);
        const float last = std::min(clip_end, window.end);
        if (last <= first) continue;
        oa::Animation_Window_Span span{};
        span.update_begin = std::clamp((first-clip_begin)/(clip_end-clip_begin)*dt, 0.f, dt);
        span.update_end = std::clamp((last-clip_begin)/(clip_end-clip_begin)*dt, 0.f, dt);
        if (span.update_begin >= span.update_end) continue;
        for (std::size_t j=0; j<blade.size(); ++j) {
            const auto contact = oa::sweep_window(span, dt, paths[j], blade[j].radius*scale, target);
            if (contact.status == oa::Sweep_Status::Hit && clear(contact)) {
                result |= 1u << i;
            }
        }
    }
    return result;
}
}
