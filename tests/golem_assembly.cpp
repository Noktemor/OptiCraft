#include "mobs/village/Golem_Assembly.h"
#include <cassert>
#include <map>
#include <glm/geometric.hpp>
#include <tuple>
int main(){
    using namespace Golem_Assembly;
    using B=Block_Types;
    static_assert(!can_target_builder(true)&&can_target_builder(false));
    for(const auto axis:{glm::ivec3(1,0,0),glm::ivec3(0,0,1)}){
        const glm::ivec3 head{31,67,31},middle{31,66,31},foot{31,65,31},support{31,64,31};
        const auto key=[](glm::ivec3 p){return std::tuple{p.x,p.y,p.z};};
        std::map<std::tuple<int,int,int>,B> blocks;
        blocks[key(middle)]=blocks[key(foot)]=blocks[key(middle+axis)]=blocks[key(middle-axis)]=B::Iron_Block;
        blocks[key(support)]=B::Stone;
        std::optional<glm::ivec3> missing;
        const auto read=[&](glm::ivec3 p)->std::optional<B>{if(missing&&p==*missing)return {};auto pos=blocks.find(key(p));return pos==blocks.end()?B::Air:pos->second;};
        auto shape=match(head,read);
        const auto solid=[](B b){return b==B::Stone;};
        const auto no=[](glm::ivec3){return false;};
        assert(shape&&shape->foot==foot&&room(*shape,read,solid,no));
        assert(!room(*shape,read,solid,[&](glm::ivec3 p){return p==foot+axis;}));
        const auto corner=head+axis;
        blocks[key(corner)]=B::Stone;assert(!room(*shape,read,solid,no));
        blocks[key(corner)]=B::Copper_Dispenser;
        const auto shift=side_offset(head,corner,1.2f);
        assert(glm::dot(shift,glm::vec3(-axis))>.1f);
        assert(room(*shape,read,solid,no,corner));
        assert(!room(*shape,read,solid,[&](glm::ivec3 p){return p==corner;},corner));
        assert(side_offset(head,head+glm::ivec3(0,1,0),1.2f)==glm::vec3(0.f));
        blocks.erase(key(corner));missing=corner;assert(!room(*shape,read,solid,no));
        missing=support;assert(!room(*shape,read,solid,no));missing.reset();
        blocks[key(middle-axis)]=B::Air;assert(!match(head,read));
        blocks[key(middle-axis)]=B::Iron_Block;missing=middle-axis;assert(!match(head,read));
        missing.reset();blocks[key(head)]=B::Carved_Pumpkin;assert(!match(head,read));
    }
    const glm::ivec3 head{31,67,31},upper{31,66,31},lower{31,65,31},floor{31,64,31};
    auto snow=Block_Types::Snow_Block;
    std::optional<glm::ivec3> unloaded;
    bool support=true;
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(unloaded&&p==*unloaded)return {};
        if(p==upper||p==lower)return snow;
        if(p==floor&&support)return B::Stone;
        return p.x==head.x?B::Air:B::Stone;
    };
    const auto solid=[](B b){return b==B::Stone;};
    const auto unoccupied=[](glm::ivec3){return false;};
    const auto shape=match(head,read);
    assert(shape&&shape->kind==Kind::Snow&&shape->blocks().size()==2);
    assert(shape->blocks()[0]==lower&&shape->blocks()[1]==upper);
    assert(room(*shape,read,solid,unoccupied)); // one-column assembly, even with walls
    assert(!room(*shape,read,solid,[&](glm::ivec3 pos){return pos==head;}));
    unloaded=lower;assert(!match(head,read));unloaded.reset();
    support=false;assert(!room(*shape,read,solid,unoccupied));
    snow=B::Iron_Block;assert(!match(head,read));
}
