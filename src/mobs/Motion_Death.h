#pragma once
#include "mobs/Death_Admission.h"
#include <utility>
// Single actor's movement-local fatal contact. Parallel jobs never allocate
// physical loot. The serial owner consumes this ticket before the step ends.
class Motion_Death {
    float pending_=0;
    bool defer_=false;
public:
    void begin(bool defer)noexcept{pending_=0;defer_=defer;}
    bool pending()const noexcept{return pending_>0;}
    float take()noexcept{return std::exchange(pending_,0.f);}
    template<class Actor> void damage(Actor& actor,float amount){
        if(!defer_){actor.take_drowning_damage(amount);return;}
        const auto reject=[&]{pending_=amount;return false;};
        auto callback=reject;
        actor.take_drowning_damage(amount,Death_Admission::from(callback));
    }
};
