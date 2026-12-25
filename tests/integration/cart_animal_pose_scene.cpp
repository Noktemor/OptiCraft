#include "mobs/Mob.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/animals/Pig.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
struct Feet {float x=0,z=0,min_y=100;unsigned n=0;};
static Feet feet(const Mob& m,float scale=1.f) {
    std::array<int,4> ids{m.bone_index("LegFL"),m.bone_index("LegFR"),m.bone_index("LegBL"),m.bone_index("LegBR")};
    std::array<glm::mat4,4> frames{};
    ck(m.sample_joint_transforms(ids,0,{0,0,0},0,frames),"real skin joints");
    const auto asset=m.model_asset();const auto& bones=asset->get_bones();
    Feet result;
    for(size_t i=0;i<ids.size();++i){
        const auto skin=frames[i]*bones[ids[i]].inverse_bind_matrix;
        for(int j=0;j<3;++j)ck(std::abs(glm::length(glm::vec3(skin[j]))-scale)<.001f,"leg rigid, no artificial shrink");
        for(const auto& v:asset->get_cpu_vertices()){
            bool attached=false;for(int j=0;j<4;++j)if(v.joint_indices[j]==ids[i]&&v.joint_weights[j]>.99f)attached=true;
            if(!attached)continue;
            const auto q=glm::vec3(skin*glm::vec4(v.position,1));
            result.min_y=std::min(result.min_y,q.y);
            if(q.y<=.25f*scale){result.x=std::max(result.x,std::abs(q.x));result.z=std::max(result.z,std::abs(q.z));++result.n;}
        }
    }
    ck(result.n>0,"foot geometry");return result;
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    for(const auto* name:{"pig","cow","sheep"}){
        Mob m;ck(m.load(std::string("assets/mobs/")+name+".glb"),"original asset");m.play_animation("Idle");
        const auto original=m.model_asset();const auto normal=feet(m);
        ck(m.set_cart_quadruped_pose(true),"cart pose");
        const auto tucked=feet(m);
        std::cout<<name<<" feet normal x/z "<<normal.x<<' '<<normal.z<<" -> "<<tucked.x<<' '<<tucked.z<<" min_y "<<tucked.min_y<<"\n";
        ck(tucked.x<=.36f&&tucked.z<=.38f&&tucked.min_y>=-.04f&&m.model_asset()==original,"adult feet inside cart floor");
        m.set_scale(.6f);const auto young=feet(m,.6f);ck(young.x<=.36f&&young.z<=.38f,"young feet");
        m.set_scale(1.f);ck(m.set_cart_quadruped_pose(false),"ordinary pose");
        const auto reverted=feet(m);ck(std::abs(normal.x-reverted.x)<.00001f&&std::abs(normal.z-reverted.z)<.00001f&&std::abs(normal.min_y-reverted.min_y)<.00001f,"standing geometry exactly restored");
    }
    Passive_Animal sheep(Passive_Kind::Sheep,"Moss",{1,706,1});
    ck(sheep.load_model()&&sheep.seat_in_boat(9,{1,706,1},0,true),"same sheep cart");
    ck(sheep.beacon_visual().cart_quadruped_pose()&&sheep.dye_fleece(5)&&sheep.beacon_visual().cart_quadruped_pose()&&sheep.fleece_color()==5,"dye retains pose");
    ck(feet(sheep.beacon_visual()).z<=.38f,"dyed feet still inside");
    sheep.leave_boat({2,706,1});ck(!sheep.beacon_visual().cart_quadruped_pose()&&sheep.seat_in_boat(10,{2,706,1},0)&&!sheep.beacon_visual().cart_quadruped_pose(),"boat remains unchanged");
    Pig pig("Pig",{1,706,1});ck(pig.load_model("assets/mobs/pig.glb")&&pig.seat_in_boat(7,{1,706,1},0,true)&&pig.beacon_visual().cart_quadruped_pose(),"pig cart");pig.leave_boat({2,706,1});ck(!pig.beacon_visual().cart_quadruped_pose(),"pig restored");
    Passive_Animal chicken(Passive_Kind::Chicken,"C",{1,706,1});
    ck(chicken.load_model()&&chicken.seat_in_boat(8,{1,706,1},0,true)&&!chicken.beacon_visual().cart_quadruped_pose(),"compact original chicken");
    std::cout<<"PASS original art, rigid leg transforms, feet contained, dye/young preservation, normal and boat poses unchanged\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
