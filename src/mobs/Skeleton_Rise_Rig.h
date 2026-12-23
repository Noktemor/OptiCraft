#pragma once
#include "Opti_Anim.hpp"
#include "mobs/Skeleton_Wake.h"
#include "mobs/Skeleton_Bow.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Skeleton_Wake {
struct Bounds {oa::Vec3 lo{},hi{};};
struct Body_Box {int bone; Bounds box;};

// Shared, model-space postures and 2-bone solvers. There is no Character,
// physics/ragdoll, navigation or animator instance per sleeping skeleton.
class Rise_Rig {
public:
    Rise_Rig(oa::Skeleton skeleton, oa::Pose neutral,std::vector<Body_Box> boxes)
        : m_skeleton(std::move(skeleton)),m_neutral(std::move(neutral)),m_boxes(std::move(boxes)) {
        m_skeleton.rebuild();
        m_root=m_skeleton.find("Root");m_skull=m_skeleton.find("Skull");
        m_left_arm=m_skeleton.find("Arm_L"); m_right_arm=m_skeleton.find("Arm_R");
        m_left_forearm=m_skeleton.find("Forearm_L"); m_right_forearm=m_skeleton.find("Forearm_R");
        const int thigh[]={m_skeleton.find("Thigh_L"),m_skeleton.find("Thigh_R")};
        const int shin[]={m_skeleton.find("Shin_L"),m_skeleton.find("Shin_R")};
        m_ok=m_root>=0&&m_skull>=0&&m_left_arm>=0&&m_right_arm>=0&&m_left_forearm>=0&&m_right_forearm>=0;
        for(int i=0;i<2;++i){
            m_ok=m_ok&&thigh[i]>=0&&shin[i]>=0;
            m_legs[i].bones={thigh[i],shin[i]};
            m_legs[i].effector={0.f,-.337f,.003f};
            m_legs[i].pole={0.f,0.f,1.f};
        }
        m_ok=m_ok&&m_neutral.local.size()==m_skeleton.bones.size();
        if(!m_ok)return;
        m_hand.bones={m_right_arm,m_right_forearm};
        m_hand.effector={0.f,-.28f,.075f};m_hand.pole={-.6f,.05f,-.55f};
        m_grip.bones={m_left_arm,m_left_forearm};
        m_grip.effector={.0008f,-.248f,.001f};m_grip.pole={.6f,.03f,-.50f};
        m_rest[0]=make_pose(.37f,.015f,11.f,-104.f,96.f,12.f,8.f);
        m_rest[1]=make_pose(.28f,.15f,-86.f,-15.f,12.f,-5.f,12.f);
        m_seated_grab=m_rest[0];
        const auto lean=oa::from_euler_xyz_deg({24.f,-6.f,-24.f});
        const auto lock_legs=lean.conjugate()*m_seated_grab.local[m_root].r;
        m_seated_grab.local[m_root].r=lean;
        m_seated_grab.local[m_root].t.x=.05f;
        for(const auto& leg:m_legs){
            auto& r=m_seated_grab.local[leg.bones.front()].r;r=(lock_legs*r).normalized();
        }
        // Give the roll, one-knee plant, forward weight shift and extension
        // separate silhouettes. Both routes join only after the grip pickup.
        m_prop=make_pose(.29f,-.17f,-56.f,-37.f,48.f,15.f,43.f);
        m_prop.local[m_root].t.x=-.17f;
        m_prop.local[m_root].r=oa::from_euler_xyz_deg({-56.f,20.f,-37.f});
        turn(m_prop,m_legs[0].bones[0],-39.f,0,16.f);
        turn(m_prop,m_legs[0].bones[1],32.f);
        m_kneel=make_pose(.30f,.10f,44.f,-78.f,60.f,-18.f,47.f);
        m_kneel.local[m_root].t.x=-.12f;
        turn(m_kneel,m_legs[1].bones[0],43.f,0,-10.f);
        turn(m_kneel,m_legs[1].bones[1],-15.f);
        turn(m_kneel,m_skull,-15.f,9.f);
        m_lift=make_pose(.52f,.20f,29.f,-43.f,32.f,-8.f,28.f);
        m_lift.local[m_root].t.x=.09f;
        std::vector<oa::Mat4> world;
        for(int i=0;i<2;++i){
            align(m_rest[i],world,0.012f,1.f);
            m_rest_bounds[i]=bounds(world);
        }
    }
    bool valid() const noexcept{return m_ok;}
    const oa::Pose& rest(Rest what) const noexcept{return m_rest[what==Rest::Lying?1:0];}
    Bounds rest_bounds(Rest what) const noexcept{return m_rest_bounds[what==Rest::Lying?1:0];}
    const oa::Skeleton& skeleton()const noexcept{return m_skeleton;}
    Bounds sample(Rest what,float progress,const std::array<float,2>& ground,oa::Pose& out,
                  const std::array<float,3>& pickup={0,0,-1.f})const {
        thread_local std::vector<oa::Mat4> world;
        const float p=oa::saturate(progress);
        if(p<=0.f){out=rest(what);return rest_bounds(what);}
        if(p>=1.f){out=m_neutral;oa::compute_world(m_skeleton,out,world);return bounds(world);}
        const bool lying=what==Rest::Lying;
        const float pull=lying?.56f:.54f;
        const oa::Pose *a=&rest(what),*b=&m_kneel;
        float w=p/pull;
        if(p>=.81f){a=&m_lift;b=&m_neutral;w=(p-.81f)/.19f;}
        else if(p>=pull){a=&m_kneel;b=&m_lift;w=(p-pull)/(.81f-pull);}
        else if(lying){
            if(p<.30f){b=&m_prop;w=p/.30f;}
            else {a=&m_prop;w=(p-.30f)/(pull-.30f);}
        }else{
            if(p<.36f){b=&m_seated_grab;w=p/.36f;}
            else {a=&m_seated_grab;w=(p-.36f)/(pull-.36f);}
        }
        w=oa::smoothstep01(w);
        out.local.resize(m_neutral.local.size());
        for(size_t i=0;i<out.local.size();++i)out.local[i]=oa::blend(a->local[i],b->local[i],w);
        const float arrive=oa::smoothstep01((p-.32f)/.26f);
        const float release=1.f-oa::smoothstep01((p-.73f)/.27f);
        const float support=arrive*release;
        const float trailing=lying
            ? oa::smoothstep01((p-.05f)/.14f)*(1.f-oa::smoothstep01((p-.32f)/.24f))
            : 0.f;
        const auto height=[](float y){return std::isfinite(y)?std::clamp(y,-.16f,.16f):0.f;};
        align(out,world,.018f,release);
        if(std::max(support,trailing)>.001f){
            for(int i=0;i<2;++i){
                const float side=i==0?1.f:-1.f;
                const oa::Vec3 target{side*.145f,.047f+height(ground[i]),
                    i==0?.17f+.17f*release:-.13f*release+.05f};
                const float start=i==0?1.f:oa::smoothstep01((p-.53f)/.24f);
                if(i==1&&trailing>.001f){
                    const float slide=oa::smoothstep01((p-.18f)/.24f);
                    oa::solve_ik(m_skeleton,out,world,m_legs[i],
                        {-.18f,.059f+height(ground[i]),oa::lerp(.50f,.17f,slide)},trailing*.96f);
                }
                if(support*start>.001f)
                    oa::solve_ik(m_skeleton,out,world,m_legs[i],target,support*start*.92f);
            }
        }
        const float hand=oa::smoothstep01((p-.08f)/.18f)*
            (1.f-oa::smoothstep01((p-.49f)/.22f))*(lying?.99f:.79f);
        if(hand>.001f){
            const float z=lying?oa::lerp(-.37f,.17f,oa::smoothstep01((p-.22f)/.44f)):.24f;
            oa::solve_ik(m_skeleton,out,world,m_hand,{-.45f,.075f,z},hand);
        }
        const float touch_in=lying?.16f:.16f;
        const float touch_full=lying?.29f:.36f;
        const float unpin=lying?.35f:.43f;
        const float end=lying?.50f:.60f;
        const float reach=oa::smoothstep01((p-touch_in)/(touch_full-touch_in))*
            (1.f-oa::smoothstep01((p-unpin)/(end-unpin)));
        const oa::Vec3 grip=pickup[2]<0.f
            ? oa::Vec3{lying?.51f:.53f,Skeleton_Bow::floor_height(lying),lying?-.31f:.27f}
            : oa::Vec3{pickup[0],pickup[2],pickup[1]};
        if(reach>.001f)oa::solve_ik(m_skeleton,out,world,m_grip,grip,reach);
        // Ground alignment can move the shoulders. At contact, finish the
        // reach with the grip locked to the prop instead of dragging it up
        // from the floor before the fingers actually get there.
        align(out,world,.015f,release);
        if(reach>.78f)oa::solve_ik(m_skeleton,out,world,m_grip,grip,
            oa::smoothstep01((reach-.78f)/.22f)*.82f);
        return bounds(world);
    }
private:
    oa::Skeleton m_skeleton;
    oa::Pose m_neutral,m_seated_grab,m_prop,m_kneel,m_lift;
    std::vector<Body_Box> m_boxes;
    std::array<oa::Pose,2> m_rest;
    std::array<Bounds,2> m_rest_bounds{};
    std::array<oa::IK_Chain,2> m_legs;
    oa::IK_Chain m_hand,m_grip;
    int m_root=-1,m_skull=-1,m_left_arm=-1,m_right_arm=-1,m_left_forearm=-1,m_right_forearm=-1;
    bool m_ok=false;

    static void turn(oa::Pose& pose,int bone,float x,float y=0.f,float z=0.f){
        pose.local[bone].r=(pose.local[bone].r*oa::from_euler_xyz_deg({x,y,z})).normalized();
    }
    oa::Pose make_pose(float height,float forward,float root,float leg,float knee,float arm,float forearm)const{
        oa::Pose pose=m_neutral;
        pose.local[m_root].t.y=height;pose.local[m_root].t.z+=forward;
        auto turn=[&](int id,float x,float y=0.f,float z=0.f){
            pose.local[id].r=(pose.local[id].r*oa::from_euler_xyz_deg({x,y,z})).normalized();
        };
        turn(m_root,root,0,root<-50.f?3.f:0.f);
        turn(m_skull,root<-50.f?14.f:-root*.48f,root<-50.f?12.f:-7.f,root<-50.f?-7.f:5.f);
        turn(m_left_arm,arm,0,17.f);
        turn(m_right_arm,arm-6.f,0,-23.f);
        turn(m_left_forearm,forearm,0,-9.f);turn(m_right_forearm,forearm+8.f,0,7.f);
        for(int i=0;i<2;++i){
            turn(m_legs[i].bones[0],leg+(i==0?-3.f:9.f),0,i==0?8.f:-9.f);
            turn(m_legs[i].bones[1],knee+(i==0?2.f:-6.f));
        }
        return pose;
    }
    Bounds bounds(const std::vector<oa::Mat4>& world)const{
        Bounds out{{1e4f,1e4f,1e4f},{-1e4f,-1e4f,-1e4f}};
        for(const auto& item:m_boxes){
            if(item.bone<0||size_t(item.bone)>=world.size())continue;
            for(unsigned i=0;i<8;++i){
                const auto p=world[item.bone].transform_point({i&1?item.box.hi.x:item.box.lo.x,
                    i&2?item.box.hi.y:item.box.lo.y,i&4?item.box.hi.z:item.box.lo.z});
                out.lo={std::min(out.lo.x,p.x),std::min(out.lo.y,p.y),std::min(out.lo.z,p.z)};
                out.hi={std::max(out.hi.x,p.x),std::max(out.hi.y,p.y),std::max(out.hi.z,p.z)};
            }
        }
        return out.lo.x<out.hi.x?out:Bounds{{-.4f,0,-.45f},{.4f,1.f,.55f}};
    }
    void align(oa::Pose& p,std::vector<oa::Mat4>& world,float floor,float weight)const{
        oa::compute_world(m_skeleton,p,world);
        const float delta=(floor-bounds(world).lo.y)*oa::saturate(weight);
        if(std::abs(delta)>.0001f){
            p.local[m_root].t.y+=delta;
            oa::compute_world(m_skeleton,p,world);
        }
    }
};
}
