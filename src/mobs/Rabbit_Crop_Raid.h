#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <optional>
#include <cmath>
namespace Rabbit_Crop_Raid {
using B=Block_Types;
inline constexpr float search_radius=4.f,contact=.95f,pause_seconds=6.f,search_seconds=1.5f;
inline constexpr unsigned search_budget=4,edit_budget=4;
inline constexpr bool mature(B crop){return crop==B::Carrot_Crop_3;}
inline constexpr bool soil(B block){return block==B::Farmland||block==B::Farmland_Wet||block==B::Wild_Farmland;}
inline glm::vec3 center(glm::ivec3 p){return glm::vec3(p)+glm::vec3(.5f,0,.5f);}
inline bool within(glm::vec3 body,glm::ivec3 p,float r){
    const auto d=center(p)-body;return std::abs(d.y)<=1.f&&d.x*d.x+d.z*d.z<=r*r;
}
template<class Read,class Visible> bool valid(glm::vec3 body,glm::ivec3 p,Read&& read,Visible&& visible,float radius=search_radius){
    if(!within(body,p,radius))return false;
    const auto crop=read(p);if(!crop||!mature(*crop))return false;
    const auto floor=read(p-glm::ivec3(0,1,0));return floor&&soil(*floor)&&visible(p);
}
template<class Read,class Visible> std::optional<glm::ivec3> target(glm::vec3 body,Read&& read,Visible&& visible){
    const auto cell=glm::ivec3(glm::floor(body));
    std::optional<glm::ivec3> best;float score=search_radius*search_radius+1.f;
    for(int y=-1;y<=1;++y)for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x){
        const auto p=cell+glm::ivec3(x,y,z);const auto d=center(p)-body;const float dist=glm::dot(d,d);
        if(dist>=score||!valid(body,p,read,visible))continue;
        score=dist;best=p;
    }
    return best;
}
}
