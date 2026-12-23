#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "rendering/Beacon_Arrow_Outline.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>
#include <tuple>

using namespace Beacon_Arrow;
static void admission(){
    static_assert(Arrow_Ammo::arrow(Block_Types::Beacon_Arrow));
    static_assert(!Arrow_Ammo::tipped(Block_Types::Beacon_Arrow));
    assert(!Arrow_Ammo::effect(Block_Types::Beacon_Arrow));
    unsigned allowed=0;
    for(unsigned i=0;i<128;++i){
        const bool survival=i&1,spectator=i&2,player=i&4,contact=i&8,automated=i&16;
        const float target=(i&32)?1.5f:0.5f,segment=(i&64)?1.f:2.f;
        const bool direct=direct_player(survival,spectator,player,contact,automated,target,segment);
        assert(direct==(survival&&!spectator&&player&&contact&&!automated&&target<=segment));
        allowed+=direct;
    }
    assert(allowed==3);
    assert(!direct_player(true,false,true,true,false,1.f,NAN));
    assert(!direct_player(true,false,true,true,false,-.1f,.5f));
    assert(landed(true,20.f,12.8f,false));
    assert(!landed(true,20.f,20.f,false)&&!landed(true,4.f,0.f,true));
    assert(!landed(false,20.f,12.8f,false)&&!landed(true,9.f,12.f,false));
}
static void timers(){
    Status_Effects live;
    live.apply(Status_Effect::Resistance,12.f,0);
    auto old=live.serialize();
    live.set_beacon_mark();
    assert(live.beacon_mark_remaining()==10.f&&live.serialize()==old);
    assert(live.has(Status_Effect::Resistance)&&!live.has(Status_Effect::Invisibility));
    assert(live.update(NAN)==0&&live.beacon_mark_remaining()==10.f);
    for(int i=0;i<199;++i)live.update(.05f);
    assert(live.beacon_mark_remaining()>.04f&&live.beacon_mark_remaining()<.06f);
    auto reopened=live;
    assert(reopened.deserialize(live.serialize())&&reopened.beacon_mark_remaining()==0.f);
    live.update(.05f);
    assert(live.beacon_mark_remaining()==0.f&&live.has(Status_Effect::Resistance));
    live.set_beacon_mark();live.update(4.f);live.set_beacon_mark();
    assert(live.beacon_mark_remaining()==10.f);
    live.clear();assert(live.beacon_mark_remaining()==0.f&&live.empty());
}
static Body::Part part(glm::vec3 lo,glm::vec3 hi){
    Body::Part p;
    for(unsigned k=0;k<p.size();++k)p[k]={k&1?hi.x:lo.x,k&2?hi.y:lo.y,k&4?hi.z:lo.z};
    return p;
}
static void contour(){
    Body b;b.count=2;b.remaining=7.f;
    b.parts[0]=part({-.2f,-.3f,0.f},{.2f,.4f,.2f});
    b.parts[1]=part({-.11f,.2f,0.f},{.11f,.58f,.2f});
    const glm::mat4 orth(1.f);
    std::set<std::pair<int,int>> pixels;
    auto capture=[&](int x,int y,int w,int h){
        assert(w>0&&h>0&&h<=3);
        for(int ix=x;ix<x+w;++ix)for(int iy=y;iy<y+h;++iy)
            assert(pixels.emplace(ix,iy).second);
    };
    auto runs=raster(b,orth,{},250,180,capture);
    assert(runs>20&&runs<300&&pixels.size()>80&&pixels.size()<420);
    assert(!pixels.contains({125,60})&&!pixels.contains({125,65})&&!pixels.contains({125,90}));
    assert(pixels.contains({100,80})&&pixels.contains({125,38})&&pixels.contains({125,116}));
    pixels.clear();
    assert(raster(b,orth,{3.f,0,0},250,180,capture)==0);
    assert(pixels.empty());
    auto behind=orth;behind[3][3]=-1.f;
    assert(raster(b,behind,{},250,180,capture)==0);
    b.remaining=0.f;
    assert(raster(b,orth,{},250,180,capture)==0&&pixels.empty());
}
int main(){
    admission();timers();contour();
    std::cout<<"PASS Beacon Arrow typed ammo, 128 route combinations, 200-tick exact expiry, transient codec, voxel contour with no inner seam and camera/cap negative\n";
}
