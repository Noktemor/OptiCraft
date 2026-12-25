#include "entities/player/Player_Model.h"
#include <iostream>
#include <stdexcept>
#include <cmath>
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static bool near(float a,float b){return std::abs(a-b)<.0001f;}
int main()try{
    Mob actor;ck(actor.load("assets/mobs/player.glb"),"real player GLB");
    ck(actor.has_skeleton()&&actor.has_animation("Idle")&&actor.has_animation("Walk"),"real rig and both animations");
    glm::vec3 lo,hi;ck(actor.get_local_bounds(lo,hi)&&near(lo.y,0)&&near(hi.y,1.8f),"actual height/feet bounds");
    actor.play_animation("Walk");actor.update(.13f);
    const auto gl=Player_Model::capture_pose(actor,{4,7,11},0,false);
    ck(gl.world.model&&gl.preview.model&&gl.world.model==gl.preview.model,"one actual asset retained by both draws");
    const auto& model=*gl.world.model;
    ck(model.get_cpu_vertices().size()==144&&model.get_cpu_indices().size()==216&&model.get_bones().size()==7,"six cuboids and seven joints");
    size_t head=0,arm=0,leg=0;
    for(size_t i=0;i<model.get_bones().size();++i){
        auto n=model.get_bones()[i].name;
        if(n=="Head")head=i;
        if(n=="Arm.R")arm=i;
        if(n=="Leg.R")leg=i;
    }
    ck(head!=0&&arm!=0&&leg!=0,"joint naming");
    for(int c=0;c<3;++c)for(int r=0;r<3;++r)ck(near(gl.world.bones[head][c][r],0),"head collapsed in first person");
    ck(glm::length(glm::vec3(gl.preview.bones[head][0]))>.9f,"head intact in full preview");
    const auto vk=Player_Model::capture_pose(actor,{4,7,11},0,true);
    ck(vk.vulkan_world.asset&&near(vk.vulkan_world.pose.model[12],4)&&near(vk.vulkan_world.pose.model[13],7),"Vulkan asset and transform");
    for(size_t j=0;j<7;++j)for(int c=0;c<4;++c)for(int r=0;r<4;++r)
        ck(near(vk.vulkan_world.pose.bones[j][c*4+r],gl.world.bones[j][c][r]),"GL/VK same actual bone matrices");
    actor.update(.27f);const auto moved=Player_Model::capture_pose(actor,{4,7,11},0,false);
    ck(moved.world.bones[arm]!=gl.world.bones[arm]&&moved.world.bones[leg]!=gl.world.bones[leg],"independent animated arm and leg");
    Player_Model production;production.ensure_loaded();ck(production.is_loaded(),"production path");
    production.update(.1f,{4,7,11},0,false,1.5f);
    auto crouch=production.capture_frame({4,7,11},0,false,0);
    ck(crouch&&near(glm::length(glm::vec3(crouch->world.transform[1])),1.5f/1.8f),"crouch visual height");
    production.reset();ck(!production.capture_frame({},0,false),"retired owner");
    std::cout<<"PASS real 144 vertices/72 triangles/7 joints, GL/Vulkan skin parity, full head, headless first person, separate limbs, crouch.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
