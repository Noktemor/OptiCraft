#include "rendering/Crown_Flecks.h"
#include <iostream>
#include <cassert>
namespace CF=Crown_Flecks;
using B=Block_Types;
constexpr B leaf_block=static_cast<B>(58),glass=static_cast<B>(260);
int main(){
    const glm::ivec3 q(0,75,0);
    bool covered=false,removed=false,stale=false;
    B east_block=B::Air, source=leaf_block;
    auto block=[&](glm::ivec3 p)->std::optional<B>{
        if(p==q)return stale?std::nullopt:std::optional(removed?B::Air:source);
        if(p==q-CF::east||p==q-CF::above||p==q-glm::ivec3(0,0,1))return leaf_block;
        if(p==q+CF::east)return east_block;
        return B::Air;
    };
    auto leaf=[](B b){return b==leaf_block;};
    auto sky=[](glm::ivec3){return 15u;};
    auto outdoor=[&](glm::ivec3){return !covered;};
    assert(CF::crown(q,block,leaf,sky));
    assert(CF::survey({0,0},73,block,leaf,sky,outdoor)==q);
    east_block=glass;assert(!CF::crown(q,block,leaf,sky));east_block=B::Air;
    source=B::Oak_Log;assert(!CF::crown(q,block,leaf,sky));source=leaf_block;
    stale=true;assert(!CF::crown(q,block,leaf,sky));stale=false;
    covered=true;assert(!CF::survey({0,0},73,block,leaf,sky,outdoor));covered=false;
    Block_Properties prop{};
    prop.mesh_type=Block_Mesh_Type::Flora;prop.mesh_style=Block_Mesh_Style::Block;prop.shape=Block_Shape::None;
    assert(CF::real_leaf(58,prop)&&CF::real_leaf(static_cast<Block_ID>(B::Oak_Leaf),prop));
    prop.mesh_type=Block_Mesh_Type::Solid;
    assert(!CF::real_leaf(260,prop)&&!CF::real_leaf(56,prop));
    const auto a=CF::flight(q,.4f,1), b=CF::flight(q,1.5f,1);
    assert(b.center.x>a.center.x+.7f&&b.center.z>a.center.z+.12f&&b.center.y<a.center.y-.30f);
    CF::Sampler sampler;CF::Frame f;
    unsigned seen=0, calm=0;
    bool stale_checked=false;
    for(uint64_t tick=0;tick<440;++tick){
        const bool gust=CF::gust_age(q,double(tick)*.05)<2.08f;
        sampler.update(true,1.f,{3.5f,73.6f,7.f},22,tick,block,leaf,sky,outdoor,f);
        assert(f.count<=CF::cap);
        if(!gust){assert(!f.count);++calm;}
        if(f.count){
            ++seen;
            if(!stale_checked){
                removed=true;
                sampler.update(true,1.f,{3.5f,73.6f,7.f},22,tick,block,leaf,sky,outdoor,f);
                assert(!f.count);
                removed=false;stale_checked=true;
            }
        }
    }
    assert(seen>5&&calm>200&&stale_checked);
    covered=true;
    for(uint64_t tick=440;tick<650;++tick){
        sampler.update(true,1.f,{3.5f,73.6f,7.f},22,tick,block,leaf,sky,outdoor,f);
        if(tick>=448)assert(!f.count);
    }
    std::cout<<"PASS leaf cluster filter, log/glass/unloaded/removed/calm tests, outdoor and strictly capped flight.\n";
}

