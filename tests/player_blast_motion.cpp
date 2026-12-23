#include "entities/effects/Player_Blast_Motion.h"
#include "entities/hostile/Hostile_Extras.h"
#include "world/enchanting/Armor_Wards.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>

using namespace Player_Blast_Motion;
static bool near(glm::vec3 a,glm::vec3 b){return glm::length(a-b)<.00008f;}

int main(){
    const glm::vec3 c{4.5f,6.5f,4.5f},feet{.5f,6.f,4.5f};
    const auto plain=launch(feet,c,8,2,0,true);
    assert(plain.x<0&&plain.y>0&&plain.z==0);
    for(int rank=0;rank<=4;++rank){
        const auto pair=launch(feet,c,8,2,rank,true);
        const auto half=launch(feet,c,8,1,rank,true);
        const auto air=launch(feet,c,8,2,rank,false);
        assert(near(pair,plain*(1.f-.15f*float(rank))));
        assert(near(half,pair*.5f)&&near(air,{pair.x,pair.y*(2.5f/4.f),pair.z}));
        assert(launch(feet,c,8,0,rank,true)==glm::vec3{});
    }
    assert(near(launch(feet,c,8,100,500,true),plain*.4f));
    assert(launch(c,c,8,2,0,true)==glm::vec3(0,4,0));
    for(const auto q:{glm::vec3{7.99f,0,0},glm::vec3{0,0,-7.99f},glm::vec3{4,0,1}})
        assert(glm::dot(glm::vec3(q.x,0,q.z),launch(c+q,c,8,2,0,true))>0);
    for(const auto q:{c+glm::vec3(8,0,0),glm::vec3(9.e6f,0,0),
                     glm::vec3(std::numeric_limits<float>::quiet_NaN(),0,0)})
        assert(launch(q,c,8,2,0,true)==glm::vec3{});
    for(float reach:{-1.f,0.f,20.f,std::numeric_limits<float>::infinity()})
        assert(launch(feet,c,reach,2,0,true)==glm::vec3{});

    // Two pre-edit voxel rays: whole cover/missing cells are conservative,
    // source may be occupied. Removing the wall later must not alter a receipt.
    bool wall=true,available=true;
    const auto rays=[&](){
        unsigned n=0;
        for(float y:{.63f,1.44f})n+=Hostile_Extras::clear_segment(c,feet+glm::vec3(0,y,0),
            [&](glm::ivec3 p){return (p.x!=2||available)&&!(p.x==2&&wall);});
        return n;
    };
    const auto preedit=rays();
    assert(!preedit);
    wall=false;assert(rays()==2);
    assert(launch(feet,c,8,preedit,0,true)==glm::vec3{});
    available=false;assert(!rays());

    glm::vec2 repeated{};
    for(int n=0;n<500;++n)repeated=merge(repeated,{4.2f,4.2f});
    assert(glm::length(repeated)<=max_horizontal+.0001f);
    assert(movement({12.f,0},{8.f,0})==glm::vec2{});
    assert(glm::length(movement({10.f,0},{8.f,0})+glm::vec2(10.f,0))<=combined_horizontal_limit);
    assert(glm::length(movement({0.f,10.f},{8.f,2})+glm::vec2(0,10.f))<=combined_horizontal_limit);
    assert(lift(-12.f,4.f)==4.f&&lift(3.25f,3.f)==.75f&&lift(4.f,4.f)==0.f&&lift(11.f,4.f)==0.f);
    using namespace Armor_Wards;
    for(int points:{0,8,20})assert(mitigate_round_up(7,points)==(points==0?7:points==8?5:2));
    std::cout<<"PASS isolated player blast motion: bounded/rank/axis matrix, prior cover, unavailable cells, transient motion cap and independent unchanged HP\n";
}
