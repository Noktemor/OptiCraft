#pragma once

#include "mobs/Boss_Choreography.h"
#include "Opti_Anim_Sweep.hpp"
#include <algorithm>
#include <array>

namespace Sun_Body_Contact {
struct Probe {
    const char* joint{};
    oa::Vec3 local{};
    float radius{};
};
using Probes = std::array<Probe, 3>;
inline constexpr Probe left_toe{"Left_Foot_Toe", {0.f,.032f,.045f}, .14f};
inline constexpr Probe right_toe{"Right_Foot_Toe", {0.f,.032f,.045f}, .14f};
inline constexpr Probe left_palm{"Left_Hand_Wrist", {0.f,-.095f,.035f}, .12f};
inline constexpr Probe right_palm{"Right_Hand_Wrist", {0.f,-.095f,.035f}, .12f};

inline constexpr bool uses_body(Boss_Choreography::Sun_Move move) {
    using enum Boss_Choreography::Sun_Move;
    return move==Sun_Dash || move==Air_Step || move==Rising_Kick || move==Crown_Dance || move==Delayed_Palm;
}

inline constexpr Probes probes(Boss_Choreography::Sun_Move move, int strike) {
    using enum Boss_Choreography::Sun_Move;
    switch (move) {
        case Sun_Dash:
            // Проверяем корпус, а не край плаща и не полный габарит модели.
            return {{{"Torso",{0.f,.05f,.09f},.30f},{"Torso",{0.f,.36f,.09f},.31f},
                     {"Torso",{0.f,.64f,.09f},.31f}}};
        case Air_Step: return {{left_toe,{},{}}};
        case Rising_Kick: return {{right_toe,{},{}}};
        case Crown_Dance: return {{strike==1 ? left_palm : right_palm,{},{}}};
        case Delayed_Palm: return {{left_palm,{},{}}};
        default: return {};
    }
}

inline oa::Animation_Window_Span window(Boss_Choreography::Sun_Move move,
        const Boss_Choreography::Move_Spec& spec, int strike, float previous, float current, float dt) {
    oa::Animation_Window_Span span{};
    if (strike<0 || strike>=3 || spec.strikes[strike]<0.f || !(current>previous && dt>0.f)) return span;
    const float accent=spec.tell+spec.strikes[strike];
    // Рывок опасен при самом движении, не только на одном кадре. Остальные
    // приёмы действуют вокруг акцента хореографии и не затрагивают подготовку.
    const bool dash=move==Boss_Choreography::Sun_Move::Sun_Dash;
    const float begin=dash?spec.tell:std::max(spec.tell,accent-.16f);
    const float end=dash?spec.tell+spec.active:std::min(spec.tell+spec.active,accent+.15f);
    span.update_begin=std::clamp((begin-previous)/(current-previous),0.f,1.f)*dt;
    span.update_end=std::clamp((end-previous)/(current-previous),0.f,1.f)*dt;
    return span;
}

using Path=std::array<oa::Probe_Sample,3>;
using Paths=std::array<Path,3>;

template<class Clear>
oa::Sweep_Contact first_contact(const Probes& points,const Paths& paths,
        const oa::Animation_Window_Span& span,float dt,float scale,
        const oa::Translating_Box& target,Clear&& clear) {
    oa::Sweep_Contact best{oa::Sweep_Status::Miss};
    if (!(span.update_end>span.update_begin && scale>0.f)) return best;
    for (std::size_t i=0;i<points.size();++i) {
        if (!points[i].joint) continue;
        const auto hit=oa::sweep_window(span,dt,paths[i],points[i].radius*scale,target);
        if (hit.status==oa::Sweep_Status::Hit &&
            (best.status!=oa::Sweep_Status::Hit || hit.update_time<best.update_time) &&
            clear(hit,paths[i][0].center)) best=hit;
    }
    return best;
}
}
