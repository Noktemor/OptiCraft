#pragma once
#include <algorithm>
#include <cmath>
#include <glm/vec3.hpp>

namespace Player_Axis_Collision {
// While moving along exactly one axis with a fixed box, any nonempty
// obstacle crossing has a collision interval at least as wide as the
// moving box (minus the narrow phase's tolerances). Querying with a
// spacing smaller than that width cannot jump over it. Typical walking
// substeps are shorter, so still do exactly one endpoint query.
inline float max_spacing(float span) noexcept {
    return std::max(span*.5f,span-.004f);
}
inline bool needs_sweep(float delta,float span) noexcept {
    return std::abs(delta)>max_spacing(span);
}

// Mutates target only to the first sampled contact (or the last known
// origin on invalid input). The existing movement owner determines how
// to stop, step up, bounce or slide; never publish an intermediate move.
template<class Probe>
bool first_contact(glm::vec3 from,glm::vec3& target,int axis,float span,Probe&& probe) {
    const float delta=target[axis]-from[axis];
    if(!std::isfinite(delta)||!std::isfinite(span)||span<=.002f) {
        target=from;
        return true;
    }
    const float spacing=max_spacing(span);
    if(std::abs(delta)<=spacing)return probe(target);
    const double count=std::ceil(double(std::abs(delta))/double(spacing));
    // Teleport/discontinuous movement has a separate contract. Bound even
    // malformed physics requests; 1000 blocks/s at a normal tick is far smaller.
    if(count>4096.){target=from;return true;}
    const unsigned steps=static_cast<unsigned>(count);
    for(unsigned i=1;i<steps;++i) {
        glm::vec3 sample=from;
        sample[axis]=from[axis]+delta*(float(i)/float(steps));
        if(probe(sample)){target=sample;return true;}
    }
    return probe(target);
}
}
