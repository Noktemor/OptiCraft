#include "entities/player/Airfoil_Flight.h"
#include <cassert>
int main(){
    using namespace Airfoil_Flight;
    constexpr float dt=1.f/60.f;
    const glm::vec3 start{0,-2,-7};
    const auto sim=[&](glm::vec3 look,glm::vec3 v,bool thrust,int n){while(n--)v=advance(v,look,dt,thrust);return v;};
    auto level=sim({0,0,-1},start,false,60);
    auto dive=sim({0,-.6f,-.8f},start,false,60);
    assert(dive.y<level.y&&dive.z<level.z);
    auto pull=sim({0,.6f,-.8f},dive,false,60);
    assert(pull.y>dive.y&&pull.z>dive.z);
    auto boosted=sim({0,0,-1},start,true,60);
    assert(boosted.z<dive.z&&glm::length(boosted)<=max_speed+.001f);
    assert(!can_deploy(true,true,true,-5,true)&&can_deploy(true,true,false,-5,true));
    assert(!can_deploy(false,true,false,-5,true)&&!can_deploy(true,true,false,-5,false));
    assert(glm::length(boosted*dt)/steps(boosted*dt)<=max_step);
}
