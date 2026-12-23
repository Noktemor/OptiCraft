#include "entities/player/Player_Axis_Collision.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>
#include <limits>

int main(){
    using namespace Player_Axis_Collision;
    glm::vec3 from{0,0,0},target{.1f,0,0};
    int calls=0;
    assert(!first_contact(from,target,0,.6f,[&](glm::vec3){++calls;return false;}));
    assert(calls==1&&target.x==.1f);
    target={.1f,0,0};calls=0;
    assert(first_contact(from,target,0,.6f,[&](glm::vec3){++calls;return true;}));
    assert(calls==1&&target.x==.1f);
    std::mt19937 gen(228);
    unsigned blocked=0,clear=0,fast=0;
    for(unsigned i=0;i<12000;++i){
        const int axis=i%3;const int sign=(i%2)?-1:1;
        const float span=axis==1?1.8f:.6f;
        const float velocity=i%6<2?5.f:(i%6<4?300.f:1000.f);
        const float delta=sign*velocity*(float(1+gen()%3)/60.f);
        from=glm::vec3{float(int(gen()%300)-150)+.3125f};
        target=from;target[axis]+=delta;
        const float a=from[axis],b=target[axis];
        // An obstacle near a random point in the sweep (or outside it).
        const float side0=a+delta*(float(gen()%1600)/1000.f-.3f);
        const float thickness=float(1+gen()%16)/64.f;
        const float side1=side0+thickness;
        const float before=axis==1?0.f:span*.5f;
        const float after=axis==1?span:span*.5f;
        constexpr float eps=1e-4f;
        const auto hits=[&](glm::vec3 p){
            ++calls;
            return p[axis]+after>side0+eps&&p[axis]-before<side1-eps;
        };
        if(hits(from))continue; // initial overlap is a separate recovery case
        calls=0;
        const bool intersects=std::max(a,b)+after>side0+eps&&std::min(a,b)-before<side1-eps;
        const bool hit=first_contact(from,target,axis,span,hits);
        if(intersects){assert(hit);++blocked;}else{assert(!hit&&target[axis]==b);++clear;}
        if(!needs_sweep(delta,span)){assert(calls==1);++fast;}
        assert(calls<=4096);
        for(int j=0;j<3;++j)if(j!=axis)assert(target[j]==from[j]);
    }
    target=glm::vec3{std::numeric_limits<float>::infinity(),0,0};calls=0;
    assert(first_contact(from,target,0,.6f,[&](glm::vec3){++calls;return false;})&&calls==0&&target==from);
    target=from; target.x+=1e6f;
    assert(first_contact(from,target,0,.6f,[&](glm::vec3){++calls;return false;})&&calls==0&&target==from);
    std::cout<<"analytic interval cases blocked="<<blocked<<" clear="<<clear<<" single probe="<<fast<<'\n';
}
