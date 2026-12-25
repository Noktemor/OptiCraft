#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <array>
#include <algorithm>
#include <glm/vec3.hpp>

// Wild stems retain meta zero. Planted branches record their incoming edge;
// each stem/crown belongs to precisely one root, even near another plant.
namespace Chorus_Cultivation {
inline constexpr uint8_t root=32,crown=64,stem=96;
inline constexpr uint8_t shape_mask=0xe0u,edge_mask=7u;
inline constexpr float grow_seconds=50.f;
inline constexpr int height_limit=6,horizontal_limit=3;
inline constexpr size_t node_limit=24;
inline constexpr std::array<glm::ivec3,5> child_offsets{
    glm::ivec3{0,1,0},glm::ivec3{1,0,0},glm::ivec3{-1,0,0},glm::ivec3{0,0,1},glm::ivec3{0,0,-1}
};
constexpr bool is_crown(uint8_t m) noexcept{return (m&shape_mask)==crown&&(m&edge_mask)<child_offsets.size()&&!(m&0x18u);}
constexpr bool is_stem(uint8_t m) noexcept{return (m&shape_mask)==stem&&(m&edge_mask)<child_offsets.size()&&!(m&0x18u);}
constexpr bool is_child(uint8_t m) noexcept{return is_crown(m)||is_stem(m);}
constexpr uint8_t connected(uint8_t shape,unsigned edge) noexcept{return uint8_t(shape|edge);}
inline glm::ivec3 parent(glm::ivec3 p,uint8_t m) noexcept{return is_child(m)?p-child_offsets[m&edge_mask]:p;}
inline bool bounded(glm::ivec3 anchor,glm::ivec3 p)noexcept{
    const auto d=p-anchor;return d.y>=0&&d.y<=height_limit&&std::abs(d.x)<=horizontal_limit&&std::abs(d.z)<=horizontal_limit;
}
// Unknown and blocked (including an entity occupancy check) never count as air.
enum class Kind:uint8_t {Unknown,Blocked,Air,Cultivated,Soil};
struct Cell{Kind kind=Kind::Unknown;uint8_t metadata=0;};
struct Write{glm::ivec3 pos{};uint8_t metadata=0;};
struct Plan{std::array<Write,3> writes{};size_t count=0;};
enum class Support:uint8_t {Unknown,Missing,Valid};
// Check the whole directed chain, not merely the nearest adjacent block.
// This rejects orphan fruit immediately, even before timed cleanup.
template<class Read>
Support support(glm::ivec3 pos,Read&& read){
    const auto original=pos;
    std::array<glm::ivec3,node_limit> seen{};size_t count=0;
    for(;;){
        if(count>=seen.size()||std::find(seen.begin(),seen.begin()+count,pos)!=seen.begin()+count)return Support::Missing;
        seen[count++]=pos;
        const auto c=read(pos);
        if(c.kind==Kind::Unknown)return Support::Unknown;
        if(c.kind!=Kind::Cultivated)return Support::Missing;
        if(c.metadata==root){
            if(!bounded(pos,original))return Support::Missing;
            const auto earth=read(pos-glm::ivec3(0,1,0));
            return earth.kind==Kind::Unknown?Support::Unknown:earth.kind==Kind::Soil?Support::Valid:Support::Missing;
        }
        if(!is_child(c.metadata)||(count>1&&!is_stem(c.metadata)))return Support::Missing;
        pos=parent(pos,c.metadata);
    }
}

template<class Read>
Plan growth_plan(glm::ivec3 anchor,Read&& read){
    Plan out{};
    const auto start=read(anchor);
    if(start.kind!=Kind::Cultivated||start.metadata!=root)return out;
    struct Node{glm::ivec3 pos{};uint8_t metadata=0;bool has_child=false;};
    std::array<Node,node_limit> nodes{};size_t count=1;nodes[0]={anchor,root,false};
    for(size_t i=0;i<count;++i){
        for(unsigned edge=0;edge<child_offsets.size();++edge){
            const auto pos=nodes[i].pos+child_offsets[edge];
            if(!bounded(anchor,pos))continue;
            const auto cell=read(pos);
            if(cell.kind!=Kind::Cultivated||!is_child(cell.metadata)||(cell.metadata&edge_mask)!=edge)continue;
            nodes[i].has_child=true;
            if(std::any_of(nodes.begin(),nodes.begin()+count,[&](const Node& n){return n.pos==pos;}))continue;
            if(count>=node_limit)return {};
            nodes[count++]={pos,cell.metadata,false};
        }
    }
    if(count>=node_limit)return out;
    const auto air=[&](glm::ivec3 p){return bounded(anchor,p)&&read(p).kind==Kind::Air;};
    for(size_t n=count;n>0;--n){
        const auto& tip=nodes[n-1];if(tip.has_child)continue;
        // Long upright shoots develop lateral arms near their upper ends.
        // Hash determines only ordering, not ownership or persistent state.
        std::array<unsigned,2> edges{};unsigned found=0;
        if(is_crown(tip.metadata)&&tip.pos.y-anchor.y>=3&&count+2<=node_limit){
            const uint32_t hash=uint32_t(tip.pos.x)*0x9e3779b9u^uint32_t(tip.pos.z)*0x85ebca6bu^uint32_t(tip.pos.y);
            for(unsigned k=0;k<4&&found<2;++k){
                const unsigned e=1+((hash+k)&3u);if(air(tip.pos+child_offsets[e]))edges[found++]=e;
            }
            if(found<2)found=0; // prefer simple upward growth if only one side is clear
        }
        if(!found&&air(tip.pos+child_offsets[0]))edges[found++]=0;
        if(!found)continue;
        if(is_crown(tip.metadata))out.writes[out.count++]={tip.pos,connected(stem,tip.metadata&edge_mask)};
        for(unsigned i=0;i<found;++i)out.writes[out.count++]={tip.pos+child_offsets[edges[i]],connected(crown,edges[i])};
        return out;
    }
    return out;
}
}
