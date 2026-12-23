#pragma once
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Skeleton_Bow {
inline constexpr float floor_height(bool lying){return lying?.041f:.469f;}
inline constexpr float string_rest=-.0012426f;

// Bow-local floor pose. X is thickness, so its XZ silhouette is preserved
// when the string and both wooden limbs lie beside the body.
inline glm::mat4 floor_pose(glm::vec3 p,float yaw,glm::vec2 local,bool lying){
    auto ground=glm::translate(glm::mat4(1.f),p)*glm::rotate(glm::mat4(1.f),yaw,glm::vec3(0,1,0));
    ground=glm::translate(ground,glm::vec3(local.x,floor_height(lying),local.y));
    ground=glm::rotate(ground,glm::radians(90.f),glm::vec3(0,1,0));
    return glm::rotate(ground,glm::radians(lying?90.f:18.f),glm::vec3(0,0,1));
}
inline float pickup(float progress,bool lying){
    const float a=lying?.31f:.39f,b=lying?.50f:.60f;
    const float u=std::clamp((progress-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}
inline glm::mat4 blend(const glm::mat4& a,const glm::mat4& b,float t){
    if(t<=0.f)return a;
    if(t>=1.f)return b;
    const float sa=glm::length(glm::vec3(a[0])),sb=glm::length(glm::vec3(b[0]));
    if(sa<=1e-5f||sb<=1e-5f||!std::isfinite(sa)||!std::isfinite(sb))return b;
    const auto qa=glm::normalize(glm::quat_cast(glm::mat3(a)/sa));
    const auto qb=glm::normalize(glm::quat_cast(glm::mat3(b)/sb));
    auto q=glm::normalize(glm::slerp(qa,qb,t));
    glm::mat4 m=glm::mat4_cast(q)*glm::scale(glm::mat4(1.f),glm::vec3(glm::mix(sa,sb,t)));
    m[3]=glm::mix(a[3],b[3],t);
    return m;
}
inline float pose_time(float z){
    if(!std::isfinite(z))return 0.f;
    const float pulled=std::clamp(string_rest-z,0.f,.22f);
    return pulled<=.07f?pulled*.22f/.07f:.22f+(pulled-.07f)*.30f/.15f;
}
}
