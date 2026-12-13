#pragma once
#include <glm/glm.hpp>
namespace Piston_Entities {
struct Moving_Cell { glm::ivec3 source; bool slime=false; bool carries_top=false; };
}
