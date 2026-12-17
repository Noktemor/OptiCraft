#pragma once
#include <algorithm>
#include <glm/glm.hpp>

namespace Hud_Ui_Clip {
// Обрезка CPU-пакета нужна только там, где раньше использовался
// GL scissor. Координаты экранные, поля UV снизу/сверху не переставляем.
struct Rect { float x, y, w, h; };
inline thread_local const Rect* active = nullptr;
class Scope {
    const Rect* previous_;
public:
    explicit Scope(const Rect* rect) : previous_(active) { active=rect; }
    ~Scope() { active=previous_; }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};

inline bool intersect(const Rect& bounds, float& x,float& y,float& w,float& h,glm::vec4& uv) {
    const float left=std::max(x,bounds.x), right=std::min(x+w,bounds.x+bounds.w);
    const float top=std::max(y,bounds.y), bottom=std::min(y+h,bounds.y+bounds.h);
    if (right<=left || bottom<=top) return false;
    const auto original=uv;
    uv.x=glm::mix(original.x,original.z,(left-x)/w);
    uv.z=glm::mix(original.x,original.z,(right-x)/w);
    uv.w=glm::mix(original.w,original.y,(top-y)/h);
    uv.y=glm::mix(original.w,original.y,(bottom-y)/h);
    x=left; y=top; w=right-left; h=bottom-top;
    return true;
}
}
