#pragma once

#include "world/blocks/Bed_Mechanics.h"
#include "world/storage/Bed_Respawn_Save.h"
#include <array>
#include <optional>

namespace Bed_Respawn {
inline constexpr unsigned wait_ticks=120;

constexpr glm::ivec3 head_at(Anchor a) noexcept {return {a.x,a.y,a.z};}
inline Anchor from_half(glm::ivec3 at,uint8_t metadata) noexcept {
    const auto h=Bed_Mechanics::is_head(metadata)?at:Bed_Mechanics::companion(at,metadata);
    return {h.x,h.y,h.z,metadata&Block_Meta::direction_mask};
}
inline glm::vec3 focus(Anchor a) noexcept {
    return {float(a.x)+.5f,float(a.y),float(a.z)+.5f};
}

enum class State { Safe, Broken, Blocked, Unavailable };
struct Result {State state=State::Unavailable;glm::vec3 pos{0.f};};
// The caller translates only authoritative resident cells. Body clearance is
// deliberately conservative; stable full-height support, not a perch or fluid.
struct Cell {
    Block_Types type=Block_Types::Air;
    uint8_t metadata=0;
    bool bed=false, clear=false, support=false, foundation=false;
};
template<class Read,class Physical> Result resolve(Anchor a,Read&& read,Physical&& physical){
    if(!valid(a))return {State::Broken};
    const glm::ivec3 head=head_at(a);
    const auto d=Bed_Mechanics::forward(static_cast<uint8_t>(a.facing));
    const glm::ivec3 foot=head-d,above{0,1,0};
    const auto h=read(head),f=read(foot);
    if(!h||!f)return {State::Unavailable};
    if(!h->bed||!f->bed||h->type!=f->type||!Bed_Mechanics::is_head(h->metadata)||
       (h->metadata&Block_Meta::direction_mask)!=a.facing||!Bed_Mechanics::paired(h->metadata,f->metadata))
        return {State::Broken};
    const auto h_open=read(head+above),f_open=read(foot+above);
    const auto h_support=read(head-above),f_support=read(foot-above);
    if(!h_open||!f_open||!h_support||!f_support)return {State::Unavailable};
    if(!h_open->clear||!f_open->clear||!h_support->foundation||!f_support->foundation)return {State::Blocked};
    const glm::ivec3 side{-d.z,0,d.x};
    const std::array candidates={head+side,head-side,foot+side,foot-side,head+d,foot-d,
                                 head+d+side,head+d-side,foot-d+side,foot-d-side};
    bool unavailable=false;
    for(const auto p:candidates){
        const auto support=read(p-above),feet=read(p),upper=read(p+above);
        if(!support||!feet||!upper){unavailable=true;continue;}
        if(!support->support||!feet->clear||!upper->clear)continue;
        const glm::vec3 position{float(p.x)+.5f,float(p.y),float(p.z)+.5f};
        if(physical(position))return {State::Safe,position};
    }
    return {unavailable?State::Unavailable:State::Blocked};
}
}
