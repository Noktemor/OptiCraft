#pragma once

// GLM GTX requires this macro before its headers are included.
#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Knight_Gaze {

inline constexpr float max_yaw=43.f;
inline constexpr float look_down=56.f;
inline constexpr float look_up=24.f;

struct Angles {
    float yaw=0.f;
    float pitch=0.f;
};

// Поворот головы ограничивается относительно корпуса, не расширяя сектор ИИ.
inline Angles toward(glm::vec3 direction,float body_yaw) {
    const float horizontal=std::hypot(direction.x,direction.z);
    const float yaw=horizontal>.001f?glm::degrees(std::atan2(direction.x,direction.z)-body_yaw):0.f;
    return {std::clamp(std::remainder(yaw,360.f),-max_yaw,max_yaw),
            std::clamp(glm::degrees(std::atan2(direction.y,horizontal)),-look_down,look_up)};
}

inline Angles approach(Angles current,Angles goal,float dt,bool tracking) {
    const float speed=tracking?190.f:115.f;
    const float blend=1.f-std::exp(-std::max(dt,0.f)*(tracking?15.f:9.f));
    const auto turn=[&](float from,float to) {
        return from+std::clamp((to-from)*blend,-speed*dt,speed*dt);
    };
    return {turn(current.yaw,goal.yaw),turn(current.pitch,goal.pitch)};
}

inline glm::vec3 direction(Angles gaze,float body_yaw) {
    const float azimuth=body_yaw+glm::radians(gaze.yaw);
    const float pitch=glm::radians(gaze.pitch);
    return {std::sin(azimuth)*std::cos(pitch),std::sin(pitch),std::cos(azimuth)*std::cos(pitch)};
}

// Вносим мировую поправку в локальную анимацию шеи. Ноги, торс и руки
// не наследуют её; сохраняется анимированный наклон головы вокруг луча взгляда.
inline glm::quat neck_offset(const glm::mat4& neck,const glm::mat4& head,
                             glm::vec3 desired,float weight) {
    glm::mat3 orientation;
    for (int axis=0;axis<3;++axis) {
        const glm::vec3 column=glm::vec3(neck[axis]);
        if (glm::dot(column,column)<1e-8f) return glm::quat(1,0,0,0);
        orientation[axis]=glm::normalize(column);
    }
    const glm::vec3 forward=glm::vec3(head[2]);
    if (glm::dot(forward,forward)<1e-8f) return glm::quat(1,0,0,0);
    const auto basis=glm::normalize(glm::quat_cast(orientation));
    const auto delta=glm::rotation(glm::normalize(forward),desired);
    const float degrees=glm::degrees(glm::angle(delta));
    const float mix=std::clamp(weight,0.f,1.f)*std::min(1.f,67.f/std::max(degrees,.001f));
    const auto limited=glm::slerp(glm::quat(1,0,0,0),delta,mix);
    return glm::normalize(glm::conjugate(basis)*limited*basis);
}
}
