#include "world/combat/Egg_Hatch.h"
#include <array>
#include <cassert>

int main(){
    std::array<unsigned,5> samples{};
    for(uint32_t roll=0;roll<256;++roll)++samples[Egg_Hatch::count(roll)];
    assert(samples[0]==224&&samples[1]==31&&samples[4]==1);
    const glm::vec3 impact{4.f,10.f,3.f},east{1,0,0};
    const auto first=Egg_Hatch::spot(impact,east,[](glm::vec3 p){return p.x<4.f;});
    assert(first&&first->x<4.f&&first->y>10.f);
    const auto raised=Egg_Hatch::spot(impact,east,[](glm::vec3 p){return p.y>10.1f&&p.x<4.f;});
    assert(raised&&raised->y>10.1f);
    assert(!Egg_Hatch::spot(impact,east,[](glm::vec3 p){return p.x>4.f;}));
    assert(!Egg_Hatch::spot(impact,east,[](glm::vec3){return false;}));
}
