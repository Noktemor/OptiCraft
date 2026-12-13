#pragma once
#include "world/blocks/Block_Types.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <optional>

namespace Animal_Lead {
inline constexpr auto item=static_cast<Block_Types>(962);
enum class Mode : unsigned { None, Held, Fence };
struct State {
    Mode mode=Mode::None;
    bool paid=false;
    glm::ivec3 anchor{};
    explicit operator bool() const noexcept{return mode!=Mode::None;}
};
struct Visual {glm::vec3 animal{},anchor{};float light=0.f;};
inline bool valid(const State& s) {
    if(s.mode==Mode::Fence)return s.anchor.x>=-10'000'000&&s.anchor.x<=10'000'000&&
        s.anchor.z>=-10'000'000&&s.anchor.z<=10'000'000&&s.anchor.y>=Config::world_min_y&&s.anchor.y<=Config::world_max_y;
    return s.anchor==glm::ivec3(0)&&(s.mode==Mode::Held||(s.mode==Mode::None&&!s.paid));
}
inline bool pull(glm::vec3 from,glm::vec3 to) {const auto d=from-to;return d.x*d.x+d.z*d.z>2.35f*2.35f;}
inline bool snapped(glm::vec3 from,glm::vec3 to){const auto d=from-to;return glm::dot(d,d)>12.f*12.f;}
inline glm::vec3 post(glm::ivec3 cell){return glm::vec3(cell)+glm::vec3(.5f,.7f,.5f);}
template<class Prepare>
bool release(State& s,Prepare&& prepare){
    if(!s)return false;
    if(s.paid&&!prepare())return false;
    s={};return true;
}
}
