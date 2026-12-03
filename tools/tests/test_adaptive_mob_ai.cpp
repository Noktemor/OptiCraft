#undef NDEBUG
#include "mobs/Mob_Attack_Timing.h"
#include "mobs/Knight_Combat_Planner.h"
#include "mobs/Mob_Spatial_Bins.h"
#include "mobs/Mob_Voxel_Vision.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <set>
#include <tuple>
#include <vector>
using namespace Knight_Planning;
using Clock=std::chrono::steady_clock;
int main() {
    using W=Mob_Combat::Windup;
    W windup;
    assert(windup.advance(1,true,0,3)==W::Step::Started);
    assert(windup.advance(1,true,0,3)==W::Step::Waiting);
    assert(windup.advance(1,false,0,3)==W::Step::Waiting && !windup.remaining);
    assert(windup.advance(1,true,0,2)==W::Step::Started);
    assert(windup.advance(2,true,0,2)==W::Step::Waiting && !windup.remaining);
    assert(windup.advance(2,true,0,2)==W::Step::Started);
    assert(windup.advance(2,true,0,2)==W::Step::Waiting);
    assert(windup.advance(2,true,0,2)==W::Step::Hit);
    assert(windup.advance(2,true,5,2)==W::Step::Waiting);
    std::array<Move,attacks> m{};
    m[1]={5.6f,19,.62f,2.3f,0,1,false};
    m[2]={5.8f,28,.75f,4.2f,0,1,false};
    m[3]={8.5f,29,1.05f,5.8f,0,1,true};
    m[4]={19,28,.72f,5.6f,6.16f,2,false};
    m[5]={23,34,.92f,6.5f,12,2,true};
    m[6]={16,32,1.22f,6.1f,0,3,true};
    m[7]={8,39,.82f,4.8f,0,3,true};
    m[8]={10.5f,43,1.1f,6.1f,0,3,false};
    std::array<float,attacks> bias{};bias.fill(1);
    assert(classify(5,1,0)==Retreat && classify(-5,1,0)==Rush && classify(0,-5,0)==Left && classify(0,5,0)==Right && classify(0,0,3)==Air);
    Observation close{4,0,0,0,0,Still};
    Model model;
    auto before=model.choose(m,close,1,0,false,bias,0);
    assert(before.first>0 && before.first<=3 && before.next!=before.first && before.next<=3);
    for(int i=0;i<24;++i) {
        model.record(1,close,0,19,true,close,0,false);
        model.record(2,close,0,16,true,close,0,false);
        model.record(3,close,29,0,true,close,0,false);
    }
    auto after=model.choose(m,close,1,0,false,bias,0);
    assert(after.first==3 && after.next!=3);
    // Same attack can be bad against a different observable maneuver.
    Observation retreat{4,0,6,0,0,Retreat};
    for(int i=0;i<24;++i) {
        model.record(1,retreat,19,0,true,close,0,false);
        model.record(3,retreat,0,20,true,retreat,0,false);
        model.record(2,retreat,0,20,true,retreat,0,false);
    }
    assert(model.choose(m,retreat,1,0,false,bias,0).first==1);
    // Follow-up depends on the actual prior hit, not a fixed combo table.
    Model pairs;
    for(int i=0;i<20;++i) {
        pairs.record(2,close,28,0,true,close,1,true);
        pairs.record(3,close,0,0,true,close,1,true);
        pairs.record(2,close,0,0,true,close,1,false);
        pairs.record(3,close,29,0,true,close,1,false);
    }
    assert(pairs.choose(m,close,1,1,true,bias,0).first==2);
    assert(pairs.choose(m,close,1,1,false,bias,0).first==3);
    assert(model.choose(m,{30,0,0,0,0,Still},3,0,false,bias,0).first==0);
    assert(model.choose(m,{18,0,0,0,0,Still},1,0,false,bias,0).first==0);
    assert(model.choose(m,{8,0,0,0,0,Still},1,3,true,bias,0).first==3);
    for(int i=0;i<100;++i) model.decay(.7f);
    assert(model.choose(m,close,1,0,false,bias,0).first==before.first);
    std::mt19937 rng(42);std::uniform_real_distribution<float> pos(-500,500), rad(0,60);
    Mob_Spatial_Bins bins;std::vector<std::array<float,2>> points(1000);
    for(size_t i=0;i<points.size();++i){points[i]={pos(rng),pos(rng)};bins.add(points[i][0],points[i][1],i);}bins.finish();
    for(int n=0;n<2000;++n){
        float x=pos(rng),z=pos(rng),r=rad(rng);std::set<size_t> want,got;
        for(size_t i=0;i<points.size();++i){float dx=x-points[i][0],dz=z-points[i][1];if(dx*dx+dz*dz<=r*r)want.insert(i);}
        bins.visit(x,z,r,[&](size_t i){float dx=x-points[i][0],dz=z-points[i][1];if(dx*dx+dz*dz<=r*r)assert(got.insert(i).second);return false;});
        assert(want==got);
    }
    bins.clear();bins.add(-12,-.1f,7);bins.add(-12,0,8);bins.finish();
    assert(bins.visit(-12,0,1,[](size_t i){return i==7;}));
    using Cell=std::tuple<int,int,int>;
    std::set<Cell> crossed;
    assert(Mob_Vision::clear({-.5f,.5f,.5f},{3.5f,.5f,.5f},[&](int x,int y,int z){assert(crossed.emplace(x,y,z).second);return false;}));
    assert((crossed==std::set<Cell>{{0,0,0},{1,0,0},{2,0,0}}));
    assert(!Mob_Vision::clear({3.5f,.5f,.5f},{-.5f,.5f,.5f},[](int x,int,int){return x==1;}));
    assert(!Mob_Vision::clear({.1f,.1f,.1f},{3.9f,3.9f,3.9f},[](int x,int y,int z){return x==2&&y==2&&z==2;}));
    assert(Mob_Vision::clear({.1f,.1f,.1f},{.9f,.9f,.9f},[](int,int,int){assert(false);return true;}));
    std::cout<<"PASS: planner phases, adaptation, conditioned combos, decay; 2000 differential spatial queries; voxel vision\n";
    for(int n:{150,1000,5000}) {
        points.resize(n);bins.clear();bins.reserve(n);
        for(auto& pt:points)pt={pos(rng),pos(rng)};
        long long old_checks=0,new_checks=0;size_t old_hits=0,new_hits=0;
        const auto baseline=[&] {
            old_checks=0;old_hits=0;auto t=Clock::now();
            for(size_t i=0;i<points.size();++i)for(size_t j=0;j<points.size();++j){++old_checks;float dx=points[i][0]-points[j][0],dz=points[i][1]-points[j][1];if(dx*dx+dz*dz<=100)++old_hits;}
            return std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        };
        const auto indexed=[&] {
            new_checks=0;new_hits=0;auto t=Clock::now();bins.clear();
            for(size_t i=0;i<points.size();++i)bins.add(points[i][0],points[i][1],i);bins.finish();
            for(auto pt:points)bins.visit(pt[0],pt[1],10,[&](size_t j){++new_checks;float dx=pt[0]-points[j][0],dz=pt[1]-points[j][1];if(dx*dx+dz*dz<=100)++new_hits;return false;});
            return std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        };
        baseline();indexed();assert(old_hits==new_hits);
        std::array<double,5> a{},b{};
        for(int r=0;r<5;++r) {if(r%2){b[r]=indexed();a[r]=baseline();}else{a[r]=baseline();b[r]=indexed();}assert(old_hits==new_hits);}
        std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
        std::cout<<n<<" mobs: candidate checks "<<old_checks<<" -> "<<new_checks<<", median ms "<<a[2]<<" -> "<<b[2]<<" (5 alternating repeats, build included), min/max "<<a.front()<<"/"<<a.back()<<" -> "<<b.front()<<"/"<<b.back()<<"\n";
    }
}
