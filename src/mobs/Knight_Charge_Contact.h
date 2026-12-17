#pragma once

#include "Opti_Anim_Sweep.hpp"
#include <array>

namespace Knight_Charge_Contact {

// Перенос коробки тела сводится к движению её точки у ног против
// расширенной коробки игрока. Поля min/max здесь — смещения от ног Рыцаря.
inline oa::Sweep_Contact sweep(oa::Vec3 old_feet, oa::Vec3 new_feet, float dt,
                               oa::Vec3 body_min, oa::Vec3 body_max,
                               oa::Translating_Box target) {
    target.min=target.min-body_max;
    target.max=target.max-body_min;
    const std::array<oa::Probe_Sample,2> points{{{0,old_feet},{dt,new_feet}}};
    oa::Animation_Window_Span frame{};
    frame.update_end=dt;
    return oa::sweep_window(frame,dt,points,0.f,target);
}

}
