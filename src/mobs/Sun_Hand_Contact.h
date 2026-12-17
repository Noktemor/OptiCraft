#pragma once
#include "Opti_Anim_Sweep.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace Sun_Hand_Contact {
struct Point {oa::Vec3 local; float radius;};
// Отдельная призывная рука: ладонь и две части пальцев. Размеры
// соответствуют мешу Hand; между орбитой и целью не появляется невидимый луч.
inline constexpr std::array<Point,4> hand{{
    {{-.13f,.10f,.00f},.185f},
    {{-.18f,.32f,.01f},.170f},
    {{-.33f,.51f,.01f},.133f},
    {{.04f,.43f,.01f},.128f}
}};
inline oa::Vec3 transform(oa::Vec3 point,oa::Vec3 origin,float yaw,float scale) {
    const float c=std::cos(yaw),s=std::sin(yaw);
    return origin+oa::Vec3{c*point.x+s*point.z,point.y,-s*point.x+c*point.z}*scale;
}
template<class Clear>
oa::Sweep_Contact first_contact(oa::Vec3 from,oa::Vec3 to,float old_yaw,float new_yaw,float scale,
                                float dt,float first,float last,const oa::Translating_Box& target,Clear&& clear) {
    oa::Sweep_Contact best{oa::Sweep_Status::Miss};
    if (!(dt>0.f&&first<last&&scale>0.f)) return best;
    oa::Animation_Window_Span span{};
    span.update_begin=std::clamp(first,0.f,dt);
    span.update_end=std::clamp(last,0.f,dt);
    if (!(span.update_begin<span.update_end)) return best;
    for (const auto& p:hand) {
        const std::array<oa::Probe_Sample,2> path{{{0.f,transform(p.local,from,old_yaw,scale)},
                                                  {dt,transform(p.local,to,new_yaw,scale)}}};
        const auto hit=oa::sweep_window(span,dt,path,p.radius*scale,target);
        if (hit.status==oa::Sweep_Status::Hit && (best.status!=oa::Sweep_Status::Hit||hit.update_time<best.update_time)
            && clear(hit)) best=hit;
    }
    return best;
}
}
