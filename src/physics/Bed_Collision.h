#pragma once
#include "world/blocks/Bed_Mechanics.h"
#include "physics/Soul_Sand_Surface.h"
#include "world/blocks/Block_Shapes.h"
#include <glm/glm.hpp>
#include <algorithm>

namespace Bed_Collision {
inline constexpr float epsilon=.0001f;
inline bool horizontal(glm::vec3 feet,float half_x,float half_z,glm::ivec3 cell,const Shape_Box& b){
    return feet.x+half_x>float(cell.x)+b.lo.x+epsilon&&feet.x-half_x<float(cell.x)+b.hi.x-epsilon&&
           feet.z+half_z>float(cell.z)+b.lo.z+epsilon&&feet.z-half_z<float(cell.z)+b.hi.z-epsilon;
}
inline float top(glm::vec3 feet,float half_x,float half_z,glm::ivec3 cell,uint8_t meta){
    Shape_Box boxes[16];const int count=shape_boxes(Block_Shape::Bed,meta,boxes);
    float height=0.f;for(int i=0;i<count;++i)if(horizontal(feet,half_x,half_z,cell,boxes[i]))height=std::max(height,boxes[i].hi.y);
    return height;
}
inline bool overlaps(glm::vec3 feet,float half_x,float half_z,float height,glm::ivec3 cell,uint8_t meta){
    Shape_Box boxes[16];const int count=shape_boxes(Block_Shape::Bed,meta,boxes);
    for(int i=0;i<count;++i){const auto& box=boxes[i];
        if(horizontal(feet,half_x,half_z,cell,box)&&feet.y<float(cell.y)+box.hi.y-epsilon&&
            feet.y+height>float(cell.y)+box.lo.y+epsilon)return true;
    }
    return false;
}
template<class World>
bool solid(const World& w,Block_Types b,int x,int y,int z,glm::vec3 feet,float half_x,float half_z,float height){
    const auto& props=get_block_props(b);
    if(b==Snow_Layers::block)return Shallow_Contact::overlaps(y,feet.y,feet.y+height,
        Snow_Layers::collision_height(w.get_block_meta_world(x,y,z)));
    if(!props.is_solid)return false;
    if(b==Block_Types::Soul_Sand)return Soul_Sand_Surface::overlaps(y,feet.y,feet.y+height);
    if(Shallow_Contact::low_soil(b))return Shallow_Contact::overlaps(y,feet.y,feet.y+height,Shallow_Contact::soil_height);
    return props.shape!=Block_Shape::Bed||overlaps(feet,half_x,half_z,height,{x,y,z},w.get_block_meta_world(x,y,z));
}
template<class World>
bool solid(const World& w,int x,int y,int z,glm::vec3 feet,float half_x,float half_z,float height){
    return solid(w,w.get_block_world(x,y,z),x,y,z,feet,half_x,half_z,height);
}
}
