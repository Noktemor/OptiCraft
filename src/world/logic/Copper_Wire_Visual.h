#pragma once
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Copper_Wire_Shape.h"
#include <algorithm>
#include <vector>

// Светящаяся полоса на открытой стороне каждой ветви провода.
// Отрицательное упакованное освещение выделено для этого материала в обоих шейдерах.
namespace Copper_Wire_Visual {
inline constexpr int radius=32;
inline constexpr size_t budget=256;
inline constexpr int max_boxes=9;
inline constexpr float offset=0.002f;

template<class Vertex>
void append(std::vector<Vertex>& out,glm::ivec3 cell,uint8_t shape_meta,int signal) {
    if(signal<=0||signal>15)return;
    Shape_Box boxes[16];
    const int count=shape_boxes(Block_Shape::Wire,shape_meta,boxes);
    const unsigned mount=Copper_Wire_Shape::decode(shape_meta).mount;
    const float packed=-float(signal);
    for(int i=0;i<count;++i){
        const auto& box=boxes[i];
        int axis=mount==0?1:mount<=2?0:2;
        bool positive=mount==0||mount==2||mount==4;
        // Подъём подсвечивается на стороне, обращённой к нижнему проводу.
        // Край вертикального бокса однозначно задаёт направление подъёма.
        if(mount==0u && box.hi.y-box.lo.y>0.5f){
            if(box.lo.z==0.f){axis=2;positive=true;}
            else if(box.hi.x==1.f){axis=0;positive=false;}
            else if(box.hi.z==1.f){axis=2;positive=false;}
            else {axis=0;positive=true;}
        }
        const int a=(axis+1)%3,b=(axis+2)%3;
        glm::vec3 normal(0.f);normal[axis]=positive?1.f:-1.f;
        glm::vec3 lo=box.lo,hi=box.hi;
        for(int j:{a,b}){
            const float inset=std::min(.0125f,(hi[j]-lo[j])*.15f);
            lo[j]+=inset;hi[j]-=inset;
        }
        lo[axis]=hi[axis]=positive?box.hi[axis]+offset:box.lo[axis]-offset;
        glm::vec3 p0=lo,p1=lo,p2=hi,p3=lo;
        p1[a]=hi[a];p3[b]=hi[b];
        auto v=[&](glm::vec3 p){p+=glm::vec3(cell);return Vertex{p.x,p.y,p.z,0.f,0.f,normal.x,normal.y,normal.z,packed};};
        const auto v0=v(p0),v1=v(p1),v2=v(p2),v3=v(p3);
        if(positive)out.insert(out.end(),{v0,v1,v2,v0,v2,v3});
        else out.insert(out.end(),{v0,v3,v2,v0,v2,v1});
    }
}
}
