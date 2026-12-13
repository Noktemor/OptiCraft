#pragma once
#include <glm/glm.hpp>
#include <limits>
#include <algorithm>
#include <cmath>

class Shield_Guard {
public:
    enum class Hand { None, Main, Off };
    static constexpr unsigned raise_ticks=5;
    void update(Hand next,int slot) noexcept {
        if(next!=hand_||(next==Hand::Main&&slot!=slot_))ticks_=0;
        hand_=next;slot_=slot;
        if(next!=Hand::None&&ticks_<raise_ticks)++ticks_;
    }
    void reset() noexcept {update(Hand::None,-1);}
    const Hand hand() const noexcept {return hand_;}
    bool active() const noexcept {return hand_!=Hand::None&&ticks_>=raise_ticks;}
    float progress() const noexcept {return float(ticks_)/raise_ticks;}
    bool blocks(glm::vec3 forward,glm::vec3 to_attacker) const noexcept {
        if(!active())return false;
        const glm::vec2 f{forward.x,forward.z},s{to_attacker.x,to_attacker.z};
        const float ff=glm::dot(f,f),ss=glm::dot(s,s),d=glm::dot(f,s);
        return std::isfinite(d)&&std::isfinite(ff)&&std::isfinite(ss)&&
            ff>1e-6f&&ss>1e-6f&&d>0.0001f*std::sqrt(ff*ss);
    }
    static int wear(int damage) noexcept {
        return damage<3?0:std::min(damage,1000)+1;
    }
private:
    Hand hand_=Hand::None;
    int slot_=-1;
    unsigned ticks_=0;
};
