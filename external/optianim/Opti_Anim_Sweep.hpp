#pragma once
#include "Opti_Anim.hpp"
#include <span>

namespace oa {
struct Probe_Sample {
    float time=0;              // Секунды от начала текущего обновления.
    Vec3 center;               // Центр в мировых координатах.
};
struct Translating_Box {
    Vec3 min,max;              // Коробка в начале обновления, в мировых координатах.
    Vec3 translation;          // Суммарное смещение за обновление.
};
enum class Sweep_Status { Invalid, Miss, Hit };
struct Sweep_Contact {
    Sweep_Status status=Sweep_Status::Invalid;
    double update_time=0;
    Vec3 point;                // Ближайшая точка на коробке цели.
    Vec3 normal;               // Направление от коробки к сфере; ноль, если центр внутри коробки.
    std::size_t segment=0;      // Индекс начальной точки отрезка.
};

// Траектория покрывает [0,dt] и содержит от 2 до 64 отсчётов.
// Между ними движение линейное; проверяется только полуоткрытое окно.
// Радиус может быть нулевым. Коробка перемещается без изменения размера и поворота.
Sweep_Contact sweep_window(const Animation_Window_Span& window,float dt,
                         std::span<const Probe_Sample> trajectory,float radius,
                         const Translating_Box& target);
}
