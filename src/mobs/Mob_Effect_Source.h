#pragma once

#include "entities/effects/Status_Effects.h"
#include <glm/glm.hpp>

// Value-only render emitter. It captures gameplay effect slots before the render
// thread creates camera-facing quads. No live Mob or effects container is borrowed.
struct Mob_Effect_Source {
    Status_Effects effects;
    glm::vec3 feet{0.0f};
    float height = 0.0f;
    float radius = 0.0f;
    bool cloud=false;
};
