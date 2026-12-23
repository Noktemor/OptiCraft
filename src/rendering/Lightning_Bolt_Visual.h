#pragma once

#include "world/chunks/Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <glm/geometric.hpp>
#include <vector>

namespace Lightning_Bolt_Visual {

inline constexpr std::size_t max_vertices = 60;

inline bool finite(glm::vec3 p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

inline void append(std::vector<Chunk_Vertex>& vertices, glm::vec3 impact,
                   uint32_t seed, float strength, glm::vec3 eye, glm::vec3 camera_right) {
    if (!finite(impact) || !finite(eye) || !finite(camera_right) ||
        !std::isfinite(strength) || strength <= 0.f ||
        glm::dot(impact-eye,impact-eye) > 160.f*160.f) return;
    strength = std::min(strength,1.f);
    auto noise = [&seed]() noexcept {
        seed += 0x9e3779b9u;
        uint32_t n = seed;
        n = (n ^ (n >> 16u)) * 0x21f0aaadu;
        n = (n ^ (n >> 15u)) * 0x735a2d97u;
        return float((n ^ (n >> 15u)) & 1023u) / 511.5f - 1.f;
    };
    std::array<glm::vec3,8> spine{};
    spine.front() = impact;
    const glm::vec3 lean = {noise()*2.5f,0.f,noise()*2.5f};
    for (std::size_t i=1;i<spine.size();++i) {
        const float t = float(i)/float(spine.size()-1);
        spine[i] = impact + lean*t + glm::vec3(noise()*1.65f,24.f*t,noise()*1.65f);
    }
    const float sign = noise() < 0.f ? -1.f : 1.f;
    const glm::vec3 fork = spine[4];
    const std::array<glm::vec3,4> branch{fork,
        fork+glm::vec3(sign*1.65f,-1.25f,noise()*.95f),
        fork+glm::vec3(sign*2.6f,-2.9f,noise()*1.55f),
        fork+glm::vec3(sign*4.1f,-4.15f,noise()*1.9f)};

    const auto tex = get_block_props(Block_Types::Quartz_Block).uv_top;
    const glm::vec2 uv((tex.x+tex.z)*.5f,(tex.y+tex.w)*.5f);
    const auto normalized = [](glm::vec3 v, glm::vec3 fallback) noexcept {
        const float d = glm::dot(v,v);
        return std::isfinite(d)&&d>1.e-8f ? v/std::sqrt(d) : fallback;
    };
    const auto strip = [&](const auto& path, float width, bool tapered) {
        std::array<glm::vec3,std::tuple_size_v<std::remove_cvref_t<decltype(path)>>> left{},right{},normals{};
        for (std::size_t i=0;i<path.size();++i) {
            const auto tangent = normalized(path[std::min(i+1,path.size()-1)] -
                                            path[i==0?0:i-1],{0.f,1.f,0.f});
            const auto eye_dir = normalized(eye-path[i],{0.f,0.f,1.f});
            const auto fallback = normalized(glm::cross(tangent,{0.f,0.f,1.f}),{1.f,0.f,0.f});
            const auto camera_side = normalized(camera_right-tangent*glm::dot(camera_right,tangent),fallback);
            const auto side = normalized(glm::cross(tangent,eye_dir),camera_side);
            const float t = float(i)/float(path.size()-1);
            const auto offset = side*(width*strength*(tapered?1.f-.78f*t:.72f+.28f*t));
            normals[i] = normalized(glm::cross(side,tangent),eye_dir);
            left[i] = path[i]-offset;
            right[i] = path[i]+offset;
        }
        const auto vertex = [&](glm::vec3 p, std::size_t i) {
            const auto n=normals[i];
            return Chunk_Vertex{p.x,p.y,p.z,uv.x,uv.y,n.x,n.y,n.z,256.f};
        };
        for(std::size_t i=1;i<path.size();++i) {
            const auto a=vertex(left[i-1],i-1), b=vertex(right[i-1],i-1);
            const auto c=vertex(right[i],i), d=vertex(left[i],i);
            vertices.insert(vertices.end(),{a,b,c,a,c,d});
        }
    };
    strip(spine,.062f,false);
    strip(branch,.036f,true);
}

} // namespace Lightning_Bolt_Visual
