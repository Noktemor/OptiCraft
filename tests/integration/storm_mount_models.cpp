#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/Mob.h"
#include <cassert>
#include <iostream>
#include <string>

int main(int argc,char** argv){
    const std::string base=argc>1?argv[1]:"assets/mobs";
    Mob omen,rider;
    assert(omen.load(base+"/storm_omen.glb")&&rider.load(base+"/storm_rider.glb"));
    assert(omen.has_skeleton()&&rider.has_skeleton());
    for(const auto clip:{"Idle","Walk"})assert(omen.has_animation(clip)&&rider.has_animation(clip));
    assert(!omen.has_animation("Attack")&&rider.has_animation("Attack"));
    glm::vec3 lo,hi,lo2,hi2;
    assert(omen.get_local_bounds(lo,hi)&&rider.get_local_bounds(lo2,hi2));
    assert(std::abs(lo.y)<.001f&&std::abs(lo2.y)<.001f);
    assert(hi.y>1.92f&&hi.y<1.95f&&hi2.y>2.56f&&hi2.y<2.60f);
    assert(hi.z>1.05f&&lo.z< -1.07f);
    assert(glm::abs(lo2.x)>.49f&&hi2.x>.49f);
    const auto sample=[](Mob& m,const char* joint,float t){
        std::array<int,1> bone{m.bone_index(joint)};
        assert(bone[0]>=0);
        std::array<glm::mat4,1> a{};
        assert(m.sample_joint_transforms(bone,t,glm::vec3(0.f),0.f,a));
        return a[0];
    };
    const auto probe=[](glm::mat4 a,glm::vec3 p){return glm::vec3(a*glm::vec4(p,1.f));};
    omen.play_animation("Walk");rider.play_animation("Walk");
    const auto hoof=glm::vec3(0.f,-.65f,0.f);
    const auto step=probe(sample(omen,"Fore.L",0.f),hoof);
    assert(glm::length(step-probe(sample(omen,"Fore.L",.32f),hoof))>.20f);
    assert(glm::length(step-probe(sample(rider,"Fore.L",0.f),hoof))<1.e-5f);
    rider.play_animation("Attack",false);
    const auto fist=glm::vec3(0.f,-.5f,0.f);
    const auto swing=probe(sample(rider,"Rider.Arm.R",.35f),fist)-probe(sample(rider,"Rider.Arm.R",.16f),fist);
    assert(swing.z>.65f);
    assert(glm::length(probe(sample(rider,"Fore.L",.35f),hoof)-
           probe(sample(rider,"Fore.L",.16f),hoof))<1.e-5f);
    // Upper target and low equine target both belong to the one composite rig.
    const auto upper=rider.raycast_body_part({0.f,2.32f,4.f},{0.f,0.f,-1.f},6.f);
    const auto lower=rider.raycast_body_part({0.f,1.13f,4.f},{0.f,0.f,-1.f},6.f);
    assert(upper.distance>0.f&&lower.distance>0.f);
    assert(omen.raycast_body_part({0.f,2.32f,4.f},{0.f,0.f,-1.f},6.f).distance<0.f);
    std::cout<<"original storm rigs load, feet/yaw/bounds, shared equine Walk phase, independent forward melee Attack and one composite body's upper/lower rays PASS\n";
}
