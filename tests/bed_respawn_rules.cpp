#include "world/blocks/Bed_Respawn_Rules.h"
#include "world/blocks/Bed_Threat.h"
#include <limits>
#include <cassert>
#include <iostream>
#include <optional>
#include <vector>

using namespace Bed_Respawn;
using B=Block_Types;
int main(){
    assert((decode("R1 -31 32 64 2")==Anchor{-31,32,64,2}));
    assert(encode({-31,32,64,2})=="R1 -31 32 64 2");
    for(const auto* invalid:{"","R0 1 2 3 2","R1 -0 1 0 0","R1 01 0 0 0","R1 0 0  0 0",
          "R1 0 0 0 0 trailing","R1 0 0 0 0 ","R1 -8000000 0 0 0","R1 2147483648 0 0 0",
          "R1 0 -256 0 0","R1 0 1023 0 0","R1 0 0 0 4","R1 0 0 0 -1","R1 +1 0 0 0","R1 1 1 -"})
        assert(!decode(invalid));
    for(uint8_t facing=0;facing<4;++facing){
        const glm::ivec3 head{0,32,-32},d=Bed_Mechanics::forward(facing),foot=head-d;
        const auto anchor=from_half(foot,facing);
        assert(anchor==from_half(head,Bed_Mechanics::other_meta(facing))&&head_at(anchor)==head);
        const glm::ivec3 above{0,1,0},side{-d.z,0,d.x};
        const glm::ivec3 favored=head+side;
        const auto other_bed=static_cast<B>(910);
        const auto prototype=static_cast<B>(909);
        bool missing=false,broken=false,changed_face=false,replaced=false,roof=false,floating=false,
             blocked=false,first_missing=false;
        const auto read=[&](glm::ivec3 p)->std::optional<Cell>{
            if(p==head&&missing)return {};
            if(p==head&&!broken)
                return Cell{prototype,static_cast<uint8_t>(Bed_Mechanics::kHead|(changed_face?((facing+1u)&3u):facing)),true,false,false,false};
            if(p==foot)return Cell{replaced?other_bed:prototype,facing,true,false,false,false};
            if(roof&&p==head+above)return Cell{B::Stone,0,false,false,true,true};
            if(floating&&p==head-above)return Cell{B::Air,0,false,true,false,false};
            if(p.y==31)return Cell{B::Stone,0,false,false,true,true};
            if(first_missing&&p==favored)return {};
            if(blocked&&p.y==32)return Cell{B::Fire,0,false,false,false,false};
            return Cell{B::Air,0,false,true,false,false};
        };
        const auto safe=[&](glm::vec3){return true;};
        assert(resolve(anchor,read,safe).state==State::Safe);
        const auto chosen=resolve(anchor,read,safe).pos;
        assert(chosen==glm::vec3(float(favored.x)+.5f,32.f,float(favored.z)+.5f));
        assert(resolve(anchor,read,[&](glm::vec3 p){return p!=chosen;}).pos!=chosen);
        assert(resolve(anchor,read,[](glm::vec3){return false;}).state==State::Blocked);
        missing=true;assert(resolve(anchor,read,safe).state==State::Unavailable);missing=false;
        broken=true;assert(resolve(anchor,read,safe).state==State::Broken);broken=false;
        changed_face=true;assert(resolve(anchor,read,safe).state==State::Broken);changed_face=false;
        replaced=true;assert(resolve(anchor,read,safe).state==State::Broken);replaced=false;
        roof=true;assert(resolve(anchor,read,safe).state==State::Blocked);roof=false;
        floating=true;assert(resolve(anchor,read,safe).state==State::Blocked);floating=false;
        blocked=true;assert(resolve(anchor,read,safe).state==State::Blocked);
        first_missing=true;assert(resolve(anchor,read,safe).state==State::Unavailable);
        blocked=false;assert(resolve(anchor,read,safe).state==State::Safe);
    }

    using Bed_Threat::nearby;
    using Bed_Threat::within;
    const auto head=focus({-32,70,-1,0});
    assert(within(head,head+glm::vec3(8,5,-8)));
    assert(within(head,head+glm::vec3(-8,-5,8)));
    assert(!within(head,head+glm::vec3(8.01f,0,0)));
    assert(!within(head,head+glm::vec3(0,-5.01f,0)));
    assert(!within(head,head+glm::vec3(0,0,-8.01f)));
    assert(!within(head,{std::numeric_limits<float>::quiet_NaN(),70,0}));
    const auto old_binding=from_half({23,71,12},Bed_Mechanics::other_meta(1));
    const auto candidate=from_half({-32,70,-1},Bed_Mechanics::other_meta(0));
    for(uint8_t facing=0;facing<4;++facing){
        const auto h=head_at(candidate);
        const auto foot=h-Bed_Mechanics::forward(facing);
        assert(focus(from_half(h,Bed_Mechanics::other_meta(facing)))==focus(from_half(foot,facing)));
    }
    const auto resident_body=head+glm::vec3(-1,0,-2);
    const auto stale_body=head+glm::vec3(0,1,0);
    const std::array local{head+glm::vec3(9,0,0),stale_body,resident_body};
    int reads=0;
    bool resident_known=false;
    const auto read=[&](glm::ivec3 p){
        ++reads;
        assert(p==glm::ivec3(-32,71,-1)||p==glm::ivec3(-33,70,-3));
        // Being in a known solid cell is still loaded: this is not an LOS test.
        const std::optional<B> cell=resident_known&&p==glm::ivec3(-33,70,-3)?std::optional(B::Stone):std::nullopt;
        return cell.has_value();
    };
    assert(!nearby(head,local,read)&&reads==2);
    resident_known=true;reads=0;
    auto spawn=old_binding;
    int day=6;
    if(!nearby(head,local,read)){spawn=candidate;++day;}
    assert(reads==2&&spawn==old_binding&&day==6);
    if(!nearby(head,std::span(local).first(2),read)){spawn=candidate;++day;}
    assert(spawn==candidate&&day==7);
    std::cout<<"PASS real bed metadata and safe-exit rules; exact hostile window/negative cells, stale residency, no wall exception or refused bind\n";
}
