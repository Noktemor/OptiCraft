#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cstddef>
#include <optional>
#include <cmath>
namespace Lightning_Attraction {
enum class Kind : unsigned { Player, Hostile, Horse, Knight, Golem };
inline constexpr float metal_radius=48.f,knight_radius=16.f;
inline constexpr int base_damage=5,iron_damage_per_piece=2;
constexpr int damage_for(unsigned pieces) noexcept {return base_damage+iron_damage_per_piece*int(pieces<4?pieces:4);}
struct Candidate {
    Kind kind=Kind::Player;
    size_t index=0; // owner-thread actor index, not persisted across ticks
    glm::vec3 impact{}; // actual head/top of the conductor
    float score=0.f;
    unsigned iron_pieces=0;
};
constexpr bool iron_piece(Block_Types b) noexcept {
    return b==Block_Types::Iron_Helmet||b==Block_Types::Iron_Chestplate||
           b==Block_Types::Iron_Leggings||b==Block_Types::Iron_Boots;
}
template<class Gear> unsigned iron_count(const Gear& gear) {
    unsigned count=0;
    for(const auto& piece:gear)if(!piece.is_empty()&&iron_piece(piece.type))++count;
    return count;
}
template<class Gear> bool wears_iron(const Gear& gear) {return iron_count(gear)!=0;}
constexpr int priority(Kind k) noexcept {return k==Kind::Knight?2:1;}
inline float distance2(glm::vec3 a,glm::vec3 b) noexcept {const auto d=a-b;return glm::dot(d,d);}
inline bool in_range(Kind k,glm::vec3 feet,glm::vec3 player) noexcept {
    const float r=k==Kind::Knight?knight_radius:metal_radius;
    return std::isfinite(distance2(feet,player))&&distance2(feet,player)<=r*r;
}
// Knight is always first within its protective radius. All other exposed
// conductors compete by distance to the originally requested strike. Stable
// tie break makes selection independent of enumeration order.
inline void consider(std::optional<Candidate>& best,Candidate c) noexcept {
    if(!std::isfinite(c.score)||c.score<0.f)return;
    if(!best||priority(c.kind)>priority(best->kind)||
        (priority(c.kind)==priority(best->kind)&&
          (c.score<best->score||(c.score==best->score&&
             (unsigned(c.kind)<unsigned(best->kind)||
              (c.kind==best->kind&&c.index<best->index))))))best=c;
}
}
