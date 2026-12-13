#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>

// The 16×16 upper door sprite's transparent pixels are x=[4,12), y=[2,11)
// in PNG coordinates (top-down). The matching in-world frame is extruded
// through the same 3/16-block thickness as the alpha-cutout slab.
namespace Door_Profile {
inline constexpr float px=1.f/16.f;
inline constexpr float thickness=3*px;
inline constexpr float window_left=4*px, window_right=12*px;
inline constexpr float window_bottom=5*px, window_top=14*px;
inline constexpr auto upper_bit=uint8_t{8};
inline constexpr bool upper(uint8_t meta) noexcept {return (meta&upper_bit)!=0u;}
inline constexpr int mate_dy(uint8_t meta) noexcept {return upper(meta)?-1:1;}
inline constexpr bool matching_half(uint8_t meta,uint8_t mate) noexcept {
    return ((meta^mate)&15u)==upper_bit;
}
inline glm::vec3 rotate(glm::vec3 p,uint8_t meta) noexcept {
    const unsigned turns=((meta&3u)+((meta&4u)!=0u))&3u;
    for(unsigned k=0;k<turns;++k)p={p.z,p.y,1.f-p.x};
    return p;
}

struct Rect {float x0,y0,x1,y1;};
inline constexpr Rect solid_face{0.f,0.f,1.f,1.f};
inline constexpr std::array frame{
    Rect{0.f,0.f,1.f,window_bottom},
    Rect{0.f,window_bottom,window_left,window_top},
    Rect{window_right,window_bottom,1.f,window_top},
    Rect{0.f,window_top,1.f,1.f}
};

// Independent of which rail the ray hit. The closed outline includes the
// outside silhouette and the inner aperture, never the seams between boxes.
inline constexpr std::size_t max_line_floats=24*2*3;
struct Outline {
    std::array<float,max_line_floats> coords{};
    std::size_t count=0;
};
inline Outline outline(glm::ivec3 clicked,uint8_t meta,bool joined) noexcept {
    Outline out;
    if(joined&&upper(meta))--clicked.y;
    const auto origin=glm::vec3(clicked);
    auto wire=[&](Rect r) {
        const std::array<glm::vec3,8> corners={
            glm::vec3(r.x0,r.y0,0.f), glm::vec3(r.x1,r.y0,0.f),
            glm::vec3(r.x1,r.y1,0.f), glm::vec3(r.x0,r.y1,0.f),
            glm::vec3(r.x0,r.y0,thickness), glm::vec3(r.x1,r.y0,thickness),
            glm::vec3(r.x1,r.y1,thickness), glm::vec3(r.x0,r.y1,thickness)
        };
        auto append=[&](unsigned i){
            const auto p=origin+rotate(corners[i],meta);
            out.coords[out.count++]=p.x;
            out.coords[out.count++]=p.y;
            out.coords[out.count++]=p.z;
        };
        for(unsigned i=0;i<4;++i){
            append(i); append((i+1u)&3u);
            append(i+4u); append(((i+1u)&3u)+4u);
            append(i); append(i+4u);
        }
    };
    wire({0.f,0.f,1.f,joined?2.f:1.f});
    if(joined||upper(meta)){
        const float y=joined?1.f:0.f;
        wire({window_left,y+window_bottom,window_right,y+window_top});
    }
    return out;
}
}
