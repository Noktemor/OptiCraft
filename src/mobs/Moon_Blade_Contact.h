#pragma once

#include "Opti_Anim_Sweep.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace Moon_Blade_Contact {

inline constexpr float no_contact=std::numeric_limits<float>::infinity();
using oa::Vec3;
struct Triangle {
    std::array<Vec3,3> points;
    Vec3 min,max;
};
struct Geometry {
    std::vector<Triangle> triangles;
    Vec3 min,max;
};

inline Vec3 minimum(Vec3 a,Vec3 b) { return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)}; }
inline Vec3 maximum(Vec3 a,Vec3 b) { return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)}; }
inline bool finite(Vec3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }

// Во время полёта клинок не вращается. Сохраняем вершины с теми же
// масштабом и yaw, что и у видимого меша, один раз при появлении.
template<class Vertex, class Position>
Geometry build(std::span<const Vertex> vertices,std::span<const uint32_t> indices,
               float scale,float yaw,Position&& position) {
    Geometry out;
    if (!(scale>0.f && std::isfinite(scale) && std::isfinite(yaw))) return out;
    const float c=std::cos(yaw),s=std::sin(yaw);
    const auto transform=[&](Vec3 p){return Vec3{c*p.x+s*p.z,p.y,-s*p.x+c*p.z}*scale;};
    out.triangles.reserve(indices.size()/3);
    for (std::size_t i=0;i+2<indices.size();i+=3) {
        if (indices[i]>=vertices.size()||indices[i+1]>=vertices.size()||indices[i+2]>=vertices.size()) continue;
        std::array<Vec3,3> triangle{transform(position(vertices[indices[i]])),
            transform(position(vertices[indices[i+1]])),transform(position(vertices[indices[i+2]]))};
        if (!finite(triangle[0])||!finite(triangle[1])||!finite(triangle[2])) continue;
        if (oa::length_sq(oa::cross(triangle[1]-triangle[0],triangle[2]-triangle[0]))<1e-16f) continue;
        const Vec3 min=minimum(triangle[0],minimum(triangle[1],triangle[2]));
        const Vec3 max=maximum(triangle[0],maximum(triangle[1],triangle[2]));
        if (out.triangles.empty()) {out.min=min;out.max=max;}
        else {out.min=minimum(out.min,min);out.max=maximum(out.max,max);}
        out.triangles.push_back({triangle,min,max});
    }
    return out;
}

inline float first_contact(const Geometry& geometry,Vec3 start,Vec3 delta,const oa::Translating_Box& target) {
    if (geometry.triangles.empty() || !finite(start) || !finite(delta) ||
        !finite(target.min) || !finite(target.max) || !finite(target.translation)) return no_contact;
    const Vec3 relative=delta-target.translation;
    // В широкой фазе используем OptiAnim: точка начала модели против
    // коробки, расширенной на границы клинка. Вырез лезвия проверяется ниже.
    oa::Animation_Window_Span frame{};
    frame.update_end=1.f;
    const std::array<oa::Probe_Sample,2> path{{{0.f,start},{1.f,start+relative}}};
    const oa::Translating_Box broad{target.min-geometry.max,target.max-geometry.min,{}};
    if (oa::sweep_window(frame,1.f,path,0.f,broad).status!=oa::Sweep_Status::Hit) return no_contact;

    const Vec3 center=(target.min+target.max)*.5f-start;
    const Vec3 half=(target.max-target.min)*.5f;
    const Vec3 local_low=target.min-start;
    const Vec3 local_high=target.max-start;
    const auto swept_low=minimum(local_low,local_low-relative);
    const auto swept_high=maximum(local_high,local_high-relative);
    constexpr std::array<Vec3,3> box_axes{{{1,0,0},{0,1,0},{0,0,1}}};
    float best=no_contact;
    for (const auto& t:geometry.triangles) {
        if (t.max.x<swept_low.x||t.max.y<swept_low.y||t.max.z<swept_low.z||
            t.min.x>swept_high.x||t.min.y>swept_high.y||t.min.z>swept_high.z) continue;
        float enter=0.f, exit=std::min(1.f,best);
        // Для каждой разделяющей оси ищем интервал времени, когда
        // проекции треугольника и коробки пересекаются.
        auto overlap=[&](Vec3 axis){
            const float len=oa::length(axis);
            if (len<1e-8f) return true;
            axis=axis/len;
            const float a=oa::dot(t.points[0],axis), b=oa::dot(t.points[1],axis), c=oa::dot(t.points[2],axis);
            const float radius=half.x*std::abs(axis.x)+half.y*std::abs(axis.y)+half.z*std::abs(axis.z);
            const float projection=oa::dot(center,axis);
            const float left=projection-radius-std::max({a,b,c})-1e-6f;
            const float right=projection+radius-std::min({a,b,c})+1e-6f;
            const float speed=oa::dot(relative,axis);
            if (std::abs(speed)<1e-8f) return left<=0.f&&right>=0.f;
            const float at_left=left/speed,at_right=right/speed;
            enter=std::max(enter,std::min(at_left,at_right));
            exit=std::min(exit,std::max(at_left,at_right));
            return enter<=exit;
        };
        const std::array<Vec3,3> edges{t.points[1]-t.points[0],t.points[2]-t.points[1],t.points[0]-t.points[2]};
        bool valid=overlap(oa::cross(edges[0],edges[1]));
        for (Vec3 axis:box_axes) {
            valid=valid&&overlap(axis);
            for (Vec3 edge:edges) valid=valid&&overlap(oa::cross(axis,edge));
        }
        if (valid&&enter<best&&enter<1.f) best=enter;
    }
    return best;
}
}
