#include "entities/animals/Pig_Ride.h"
#include "entities/animals/Horse_Jump_Charge.h"
#include <cmath>
#include <limits>
#include <stdexcept>
static void require(bool x){if(!x)throw std::runtime_error("pig ride rule");}
int main(){
    using namespace Pig_Ride;
    require(guidance({false,true,{1,0,0}})==glm::vec3(0.f));
    require(guidance({true,false,{1,0,0}})==glm::vec3(0.f));
    require(guidance({true,true,{0,1,0}})==glm::vec3(0.f));
    require(guidance({true,true,{std::numeric_limits<float>::infinity(),1,0}})==glm::vec3(0.f));
    require(guidance({true,true,{1,5,0}})==glm::vec3(3,0,0));
    const auto diag=guidance({true,true,{-3,9,4}});
    require(std::abs(glm::length(diag)-drive_speed)<.0001f&&diag.x<0&&diag.y==0&&diag.z>0);
    require(seat_at({1,2,3})==glm::vec3(1,2+seat_height,3));
    Horse_Jump_Charge::State jump;
    require(!jump.advance(.05f,true,true,true,true));
    for(int i=0;i<9;++i)require(!jump.advance(.05f,true,true,false,true));
    require(jump.progress()>.999f);
    auto peak=jump.advance(.05f,true,true,false,false);
    require(peak&&*peak>.999f&&!jump.charging);
    require(!jump.advance(.05f,true,true,false,false));
    auto tap=jump.advance(.05f,true,true,true,false);
    require(tap&&*tap==0.f);
    require(!jump.advance(.05f,true,true,true,true));
    require(!jump.advance(.05f,false,true,false,false)&&!jump.charging);
    require(!jump.advance(.05f,true,false,true,true));
    require(!jump.advance(.05f,true,true,false,true));
    require(Horse_Jump_Charge::power(3.f)<1.f&&Horse_Jump_Charge::power(3.f)>.8f);
}
