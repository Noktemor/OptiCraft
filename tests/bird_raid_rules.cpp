#include "mobs/Bird_Raid_Rules.h"
#include "mobs/Web_Rider_Rules.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main() {
    using namespace Bird_Raid;
    assert(night_due(42u,0,-1)&&night_due(3u,0,-1)&&!night_due(140u,0,-1));
    assert(!night_due(42u,0,0)&&night_due(42u,7,0));
    assert(eligible(true,true,true,true,3,42,0,-1));
    for(bool enabled:{false,true})for(bool survival:{false,true})for(bool alive:{false,true})for(bool night:{false,true})
        assert(eligible(enabled,survival,alive,night,3,42,0,-1)==(enabled&&survival&&alive&&night));
    assert(!eligible(true,true,true,true,8,42,0,-1));
    for(uint32_t seed=0;seed<4096u;++seed){
        int n=0;
        for(int day=0;day<42;++day){
            n+=night_due(seed,day,-1);
            assert(identity(seed,day)&&identity(seed,day)!=Web_Rider::identity(seed,day));
        }
        assert(n==6);
    }
    const glm::vec3 p(26.5f,75.f,-22.5f);
    for(float yaw=-180.f;yaw<180.f;yaw+=.25f)
        assert(glm::distance(p,bird_at(Bird_Riding_Pose::anchor(p,yaw),yaw))<.00001f);
    for(float v=-40.f;v<30.f;v+=.1f){
        assert(fall_speed(v,true,false)>=glide_fall_speed);
        assert(fall_speed(v,false,false)==v&&fall_speed(v,true,true)==v);
    }
    std::cout<<"bird raid: 4096/42-night schedules, disjoint local identities, carrier inverse and fall limits pass\n";
}
