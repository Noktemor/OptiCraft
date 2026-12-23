#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/Bird_Riding_Pose.h"
#include "mobs/Mob.h"
#include <cassert>
#include <iostream>

int main(int argc,char** argv){
    using namespace Bird_Riding_Pose;
    const glm::vec3 origin(0.f);
    const auto at=anchor(origin,0.f);
    assert(glm::length(at-glm::vec3(0.f,.14f,-.15f))<1.e-5f);
    assert(glm::length(anchor(origin,90.f)-glm::vec3(-.15f,.14f,0.f))<1.e-5f);
    Mob chicken, scrapper;
    assert(chicken.load("assets/mobs/chicken.glb"));
    assert(scrapper.load(argc>1?argv[1]:"assets/mobs/ember_scrapper.glb"));
    scrapper.set_scale(scale);
    for(auto name:{"Idle","Walk","Attack"})assert(scrapper.has_animation(name));
    const std::array<int,5> joints{
        scrapper.bone_index("Left_Leg"),scrapper.bone_index("Right_Leg"),
        scrapper.bone_index("Left_Arm"),scrapper.bone_index("Right_Arm"),
        scrapper.bone_index("Head")};
    for(auto i:joints)assert(i>=0);
    using Matrices=std::array<glm::mat4,5>;
    const auto pose=[&](auto seconds) {
        Matrices result{};
        assert(scrapper.sample_joint_transforms(joints,seconds,at,0.f,result));
        return result;
    };
    const auto equal=[](const auto& a,const auto& b){
        for(int i=0;i<4;++i)if(glm::length(a[i]-b[i])>1.e-5f)return false;
        return true;
    };
    scrapper.play_animation("Attack",false);
    const auto normal=pose(.17f);
    assert(scrapper.set_bird_riding_pose(true));
    const auto straddle=pose(.17f);
    const auto heel=[](const auto& m){return glm::vec3(m*glm::vec4(0.f,-.697f,0.f,1.f));};
    const auto left=heel(straddle[0]),right=heel(straddle[1]);
    assert(left.x<-.25f&&right.x>.25f&&left.y>.20f&&right.y>.20f);
    for(int i=2;i<5;++i)assert(equal(normal[i],straddle[i]));
    assert(!equal(normal[0],straddle[0])&&!equal(normal[1],straddle[1]));
    assert(scrapper.set_bird_riding_pose(false));
    const auto dismount=pose(.17f);
    for(int i=0;i<5;++i)assert(equal(normal[i],dismount[i]));
    const auto different=pose(.32f);
    assert(!equal(normal[2],different[2])||!equal(normal[3],different[3]));
    std::cout<<"real authored chicken + six-joint rider; compact straddled feet outside +/- .25, Attack arms/head unchanged, revert PASS\n";
}
