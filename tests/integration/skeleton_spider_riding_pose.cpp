#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/Mob.h"
#include "mobs/Skeleton_Riding_Pose.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace Skeleton_Riding_Pose;
    const glm::vec3 spider(0.f);
    const auto at=anchor(spider,0.f);
    const auto side=anchor(spider,90.f);
    assert(glm::length(at-glm::vec3(0.f,.15f,-.47f))<1.e-5f);
    assert(glm::length(side-glm::vec3(-.47f,.15f,0.f))<1.e-5f);
    Mob archer;
    assert(archer.load("assets/mobs/skeleton_archer.glb"));
    assert(archer.has_animation("Attack"));
    const std::array<int,6> indices{archer.bone_index(joints[0]),archer.bone_index(joints[1]),
        archer.bone_index(joints[2]),archer.bone_index(joints[3]),archer.bone_index("Bow"),
        archer.bone_index("Bowstring_Pull")};
    for(int n:indices)assert(n>=0);
    using Transforms=std::array<glm::mat4,6>;
    archer.play_animation("Attack",false);
    const auto sample=[&](float t) {
        Transforms a{};
        assert(archer.sample_joint_transforms(indices,t,at,0.f,a));
        return a;
    };
    const auto equal=[](const glm::mat4& a,const glm::mat4& b) {
        for(int i=0;i<4;++i)if(glm::length(a[i]-b[i])>1.e-5f)return false;
        return true;
    };
    // Headless production animation skin and socket evaluation, exact original model.
    const auto normal=sample(.22f);
    assert(archer.set_spider_riding_pose(true));
    const auto ridden=sample(.22f);
    assert(equal(ridden[4],normal[4])&&equal(ridden[5],normal[5]));
    assert(!equal(ridden[1],normal[1])&&!equal(ridden[3],normal[3]));
    const auto left_hip=glm::vec3(ridden[0][3]),left_knee=glm::vec3(ridden[1][3]);
    const auto right_hip=glm::vec3(ridden[2][3]),right_knee=glm::vec3(ridden[3][3]);
    assert(left_hip.y>=.83f&&right_hip.y>=.83f);
    assert(left_knee.x>.37f&&right_knee.x<-.37f);
    assert(std::abs(left_knee.y-left_hip.y)<.16f&&std::abs(right_knee.y-right_hip.y)<.16f);
    assert(archer.set_spider_riding_pose(false));
    const auto after=sample(.22f);
    for(std::size_t i=0;i<6;++i)assert(equal(after[i],normal[i]));
    std::cout<<"canonical archer hips over .825-high spider, knees outside .375-wide half-body, unchanged shooting Bow/Pull and cleared pose PASS\n";
}
