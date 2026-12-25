#pragma once
#include <glm/glm.hpp>
#include <cmath>
#include <optional>

namespace Whistler_Dance {
inline constexpr float radius=3.5f;
inline constexpr float probe_interval=.35f;
inline bool near(glm::vec3 feet,glm::ivec3 record){
    const auto d=feet-(glm::vec3(record)+glm::vec3(.5f));
    return glm::dot(d,d)<=radius*radius;
}
// Bounded, resident-only caller. Nearest active player wins deterministically.
template<class Playing>
std::optional<glm::ivec3> find(glm::vec3 feet,Playing&& playing){
    const auto base=glm::ivec3(glm::floor(feet));
    std::optional<glm::ivec3> result;
    float best=radius*radius;
    for(int y=-4;y<=4;++y)for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x){
        const auto p=base+glm::ivec3(x,y,z);
        const auto d=feet-(glm::vec3(p)+glm::vec3(.5f));
        const float squared=glm::dot(d,d);
        if(squared>best||!playing(p))continue;
        if(!result||squared<best){result=p;best=squared;}
    }
    return result;
}
inline float roll(float phase){return 13.f*std::sin(phase*4.f);}
inline float pitch(float phase){return 7.f*std::cos(phase*8.f);}
inline float bounce(float phase){return .055f*std::abs(std::sin(phase*4.f));}
}
