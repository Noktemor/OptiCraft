#include "world/decoration/Snow_Guardian_Trail.h"
#include <cassert>
#include <limits>
#include <iostream>
using B=Block_Types;
using namespace Snow_Guardian_Trail;
Block_Registry::Block_Registry(){
    m_properties.resize(600);
    auto solid=[&](B t){auto& p=m_properties[static_cast<int>(t)];p.name="Known";p.is_solid=true;return &p;};
    solid(B::Stone);solid(B::Ice);solid(B::Chest);solid(B::Water)->state=Block_State::Liquid;
    solid(static_cast<B>(526))->is_transparent=true;
    solid(static_cast<B>(523))->shape=Block_Shape::Slab;
    solid(static_cast<B>(524))->mesh_type=Block_Mesh_Type::Shaped;
    solid(static_cast<B>(525))->is_item=true;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry v;return v;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
int main(){
    assert(!step({.1f,2,.1f},{.7f,2,.7f}));
    assert(!step({.99f,2,.1f},{1.01f,2.14f,.1f}));
    assert(!step({.99f,2,.1f},{1.99f,2,.2f}));
    assert(!step({0,3,0},{std::numeric_limits<float>::quiet_NaN(),3,0}));
    assert(!step({0,3,0},{1,3,std::numeric_limits<float>::infinity()}));
    assert(!step({8e6f,3,0},{8e6f+1,3,0}));
    assert(!step({0,Config::world_min_y,0},{1,Config::world_min_y,0}));
    assert(step({.1f,32,.1f},{-.1f,31.98f,-.1f})==glm::ivec3(-1,32,-1));
    assert(step({-32.2f,-32,.1f},{-32.f,-31.98f,.1f})==glm::ivec3(-32,-32,0));
    assert(step({0,Config::world_max_y,0},{1,Config::world_max_y,0})==glm::ivec3(1,Config::world_max_y,0));
    for(auto b:{Biome_Id::Plains,Biome_Id::Taiga,Biome_Id::Snowy_Taiga,Biome_Id::Cold_Desert})assert(allowed_biome(b));
    for(auto b:{Biome_Id::Savanna,Biome_Id::Desert,Biome_Id::Badlands,Biome_Id::Jungle,Biome_Id::Count,static_cast<Biome_Id>(255)})assert(!allowed_biome(b));
    for(auto d:{Dimension_Id::Overworld,Dimension_Id::Superflat,Dimension_Id::Single_Biome,Dimension_Id::Single_Islands})assert(allowed_dimension(d));
    for(auto d:{Dimension_Id::Nether,Dimension_Id::End,Dimension_Id::Flat_Test,Dimension_Id::Void_Test,static_cast<Dimension_Id>(999)})assert(!allowed_dimension(d));
    assert(ambient_ok(0)&&ambient_ok(11)&&!ambient_ok(12)&&!ambient_ok(15));
    assert(support(B::Stone));
    for(auto b:{B::Air,static_cast<B>(526),B::Ice,B::Chest,B::Water,static_cast<B>(523),static_cast<B>(524),static_cast<B>(525),static_cast<B>(599)})assert(!support(b));
    glm::ivec3 p{-1,32,-1};int placed=0;
    const auto commit=[&](auto at,auto block){assert(p==at&&block==B::Snow_Block);++placed;return true;};
    const auto trial=[&](std::optional<B> air,std::optional<B> floor){
        return try_place(p,B::Snow_Block,[&](glm::ivec3 at){return at.y==p.y?air:floor;},commit);
    };
    assert(!trial({},B::Stone)&&!trial(B::Air,{})&&!trial(B::Water,B::Stone)&&!trial(B::Air,B::Ice)&&placed==0);
    assert(trial(B::Air,B::Stone)&&placed==1);
    std::cout<<"PASS: trail landing, seam, unknown dimensions/biomes, residency, opaque support and block light\n";
}
