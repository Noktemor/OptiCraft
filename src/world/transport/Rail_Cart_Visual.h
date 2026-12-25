#pragma once
#include <glm/glm.hpp>
struct Rail_Cart_Visual {
    glm::vec3 position{};
    glm::vec3 forward{0,0,-1};
    float packed_light=0.f;
    glm::vec3 previous{};
    float heading=0.f,previous_heading=0.f;
    bool freight=false,engine=false,fired=false,hopper=false,blast=false,blast_flash=false;
};
