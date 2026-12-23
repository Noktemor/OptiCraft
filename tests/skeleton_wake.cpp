#include "mobs/Skeleton_Rise_Rig.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <sstream>
#include <vector>
using namespace Skeleton_Wake;

int main(int argc,char**argv){
 assert(argc==2||argc==3);
 State state;state.arm(Rest::Lying);
 assert(state.dormant()&&!can_approach(36.f,0.f,true)&&!can_approach(9.f,3.f,true)&&!can_approach(9.f,0.f,false));
 assert(can_approach(25.f,1.4f,true));
 state.tick(3.f);assert(state.dormant());
 assert(state.saved()==Rest::Lying);
 state.request();state.tick(.30f);assert(!state.dormant()&&state.active()&&std::abs(state.progress()-.30f/rise_seconds)<1e-5f);
 state.request();assert(std::abs(state.progress()-.30f/rise_seconds)<1e-5f&&state.saved()==Rest::None);
 state.tick(1.3f);assert(!state.active());
 using Wild_Mob_Save::Record;
 Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=Wild_Mob_Save::skeleton_kind_id;r.hp=9.f;
 r.skeleton_rest=1;r.custom_name="Stillbone";
 std::stringstream s;Wild_Mob_Save::write(s,r);Record o;
 assert(Wild_Mob_Save::read(s,o)&&o.skeleton_rest==1&&o.hp==9.f&&o.custom_name=="Stillbone");
 r.skeleton_rest=2;std::stringstream lying;Wild_Mob_Save::write(lying,r);
 assert(Wild_Mob_Save::read(lying,o)&&o.skeleton_rest==2);
 std::ostringstream v9;Wild_Mob_Save::write(v9,r,9);
 auto old=v9.str();
 // Remove exactly the posture field before the quoted optional name suffix.
 const auto end=old.find("Stillbone");
 assert(end!=std::string::npos);
 const auto idx=old.rfind(" 2 ",end);
 assert(idx!=std::string::npos);
 old.erase(idx,2);std::istringstream v8(old);
 assert(Wild_Mob_Save::read(v8,o,8)&&o.skeleton_rest==0&&o.custom_name=="Stillbone");
 std::stringstream legacy;legacy<<Wild_Mob_Save::v8_magic<<'\n'<<old;
 Wild_Mob_Save::Store store;store.load(legacy);unsigned seen=0;
 store.each([&](const Record& cell){assert(cell.skeleton_rest==0);++seen;});assert(seen==1);
 r.kind=0;assert(!Wild_Mob_Save::valid(r));r.kind=Wild_Mob_Save::skeleton_kind_id;r.skeleton_rest=3;assert(!Wild_Mob_Save::valid(r));
 
 oa::Model model;std::string why;assert(oa::load_glb(argv[1],model,&why));
 assert(model.skeleton.size()==13&&model.find_clip("Idle")>=0&&model.find_clip("Walk")>=0&&model.find_clip("Attack")>=0);
 oa::Model bow;
 const auto bow_path=std::filesystem::path(argv[1]).parent_path().parent_path()/"items/recurve_bow.glb";
 assert(oa::load_glb(bow_path.string(),bow,&why)&&bow.skeleton.size()==2&&bow.find_clip("Draw")>=0);
 unsigned arrow=0;
 for(const auto& prim:model.primitives)for(const auto& v:prim.vertices)
  for(int j=0;j<4;++j)if(v.weights[j]>.0001f){
   assert(v.joints[j]!=10&&v.joints[j]!=11);if(v.joints[j]==12)++arrow;
  }
 assert(arrow>0);
 assert(std::abs(Skeleton_Bow::pose_time(Skeleton_Bow::string_rest-.22f)-.52f)<.0001f);
 assert(Skeleton_Bow::pickup(0.f,true)==0.f&&Skeleton_Bow::pickup(1.f,false)==1.f);

 oa::Pose idle;idle.reset_to(model.skeleton);std::vector<uint8_t> marks(idle.local.size());
 oa::Animator{}.sample_clip(model.clips[model.find_clip("Idle")],0.f,idle,marks);
 std::vector<Body_Box> boxes(model.skeleton.size());
 for(std::size_t i=0;i<boxes.size();++i)boxes[i]={int(i),{{99,99,99},{-99,-99,-99}}};
 for(const auto& prim:model.primitives)for(const auto& v:prim.vertices){
    int c=0;for(int j=1;j<4;++j)if(v.weights[j]>v.weights[c])c=j;
    const auto j=v.joints[c];if(j>=10)continue;
    const auto a=model.inverse_bind[j].transform_point(v.pos);
    auto& b=boxes[j].box;
    b.lo={std::min(b.lo.x,a.x),std::min(b.lo.y,a.y),std::min(b.lo.z,a.z)};
    b.hi={std::max(b.hi.x,a.x),std::max(b.hi.y,a.y),std::max(b.hi.z,a.z)};
 }
 boxes.resize(10);
 Rise_Rig rig(model.skeleton,idle,boxes);
 assert(rig.valid());
 const auto sit=rig.rest_bounds(Rest::Seated), lie=rig.rest_bounds(Rest::Lying);
 std::cout<<"Seated height "<<sit.hi.y<<" lying height "<<lie.hi.y<<" lying length "<<lie.hi.z-lie.lo.z<<'\n';
 assert(sit.hi.y<1.75f&&sit.hi.y>1.0f&&lie.hi.y<.9f&&lie.hi.z-lie.lo.z>1.35f);
 assert(sit.lo.y>.005f&&lie.lo.y>.005f);
 std::ofstream poses;
 if(argc==3)poses.open(argv[2]);
 for(const auto rest:{Rest::Seated,Rest::Lying}){
  oa::Pose p,flat;std::vector<oa::Mat4> world;
  for(int i=0;i<=20;++i){
    const auto b=rig.sample(rest,float(i)/20.f,{-0.11f,.12f},p);
    assert(std::isfinite(b.lo.y)&&std::isfinite(b.hi.y)&&b.lo.y>-.20f&&b.hi.y<2.4f);
    assert(p.local.size()==idle.local.size());
    for(const auto& t:p.local)assert(std::abs(oa::dot(t.r,t.r)-1.f)<.003f);
    const bool lying=rest==Rest::Lying;
    const float t=float(i)/20.f;
    if(poses||i==(lying?6:8)){
      rig.sample(rest,float(i)/20.f,{0,0},flat);
      oa::compute_world(rig.skeleton(),flat,world);
      const auto floor=Skeleton_Bow::floor_pose({0,0,0},0,lying?glm::vec2(.51f,-.31f):glm::vec2(.53f,.27f),lying);
      auto joint=glm::make_mat4(world[10].m);
      auto prop=Skeleton_Bow::blend(floor,joint,Skeleton_Bow::pickup(t,lying));
      if(poses){
        poses<<int(rest)<<' '<<i;
        for(std::size_t j=0;j<world.size();++j)for(float f:(world[j]*model.inverse_bind[j]).m) poses<<' '<<f;
        for(int c=0;c<4;++c)for(int r=0;r<4;++r)poses<<' '<<prop[c][r];
        poses<<'\n';
      }
      if(i==(lying?6:8)){
          const float gap=glm::length(glm::vec3(joint[3]-floor[3]));
          assert(gap<.07f); // grip meets the handle before the prop leaves the floor
          std::cout<<"At pickup: grip-to-anchor gap "<<gap<<'\n';
      }
    }
  }
  for(size_t i=0;i<idle.local.size();++i){
   assert(oa::length(idle.local[i].t-p.local[i].t)<1e-5f);
   assert(std::abs(oa::dot(idle.local[i].r,p.local[i].r))>.99999f);
  }
 }
 rig.sample(Rest::Lying,.69f,{-0.11f,.12f},idle);
 oa::Pose flat;rig.sample(Rest::Lying,.69f,{0,0},flat);
 assert(std::abs(oa::dot(idle.local[6].r,flat.local[6].r))<.9999f); // foot targets actually affect pose
 std::cout<<"PASS dormant state, legacy saves, planted transitions and exact Idle handoff\n";
}
