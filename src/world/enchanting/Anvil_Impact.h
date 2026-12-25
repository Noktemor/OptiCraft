#pragma once
#include <glm/glm.hpp>
namespace Anvil_Impact {
inline bool overlaps(glm::ivec3 cell,glm::vec3 lo,glm::vec3 hi) noexcept {
    const glm::vec3 a(cell),b=a+glm::vec3(1);
    return glm::all(glm::lessThan(lo,b))&&glm::all(glm::greaterThan(hi,a));
}
inline bool overlaps_feet(glm::ivec3 cell,glm::vec3 feet,float radius,float height) noexcept {
    return overlaps(cell,feet-glm::vec3(radius,0,radius),feet+glm::vec3(radius,height,radius));
}
}
