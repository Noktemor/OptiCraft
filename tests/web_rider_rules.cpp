#include "mobs/Web_Rider_Rules.h"
#include "mobs/Skeleton_Riding_Pose.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <unordered_set>
#define CHECK(x) do{ if(!(x)) {std::cerr<<#x<<" failed at "<<__LINE__<<'\n';return EXIT_FAILURE;}}while(false)
int main(){
    using namespace Web_Rider;
    CHECK(night_due(140u,0,-1));
    CHECK(!night_due(140u,0,0));
    CHECK(!night_due(140u,5,0));
    CHECK(night_due(140u,6,0));
    CHECK(!night_due(140u,-1,-1));
    CHECK(!night_due(140u,6,9));
    CHECK(eligible(true,true,true,true,1,140u,0,-1));
    CHECK(!eligible(false,true,true,true,1,140u,0,-1));
    CHECK(!eligible(true,false,true,true,1,140u,0,-1));
    CHECK(!eligible(true,true,false,true,1,140u,0,-1));
    CHECK(!eligible(true,true,true,false,1,140u,0,-1));
    CHECK(!eligible(true,true,true,true,8,140u,0,-1));
    CHECK(retry_ticks==60);
    std::unordered_set<uint64_t> ids;
    for(uint32_t seed=0;seed<4096;++seed){
        unsigned window=0;
        for(int day=0;day<36;++day){
            if(night_due(seed,day,-1))++window;
            CHECK(identity(seed,day)!=0&&ids.insert(identity(seed,day)).second);
        }
        CHECK(window==6);
    }
    CHECK(identity(0xffffffffu,std::numeric_limits<int>::max())==0xffffffff80000000ull);
    const glm::vec3 p{32.02f,61.f,-64.08f};
    for(float angle=-720;angle<=720;angle+=1.f){
        const auto q=Skeleton_Riding_Pose::anchor(p,angle);
        CHECK(std::abs(q.y-(p.y+.15f))<=.0001f);
        CHECK(std::abs(glm::length(glm::vec2(q.x-p.x,q.z-p.z))-.47f)<=.0001f);
        CHECK(glm::length(q-Skeleton_Riding_Pose::anchor(p,angle+360.f))<=.0001f);
    }
    std::cout<<"web rider rules: 4096 seed/night windows, 147456 unique identities, seat rotations and gates OK\n";
}
