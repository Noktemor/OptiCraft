#include "world/fluids/Sponge.h"
#include "world/structures/Ocean_Loot.h"
#include <array>
#include <cassert>
#include <set>

int main(){
    auto a=Sponge::collect({0,0,0},[](glm::ivec3 p){return p.x>0 && p.y==0 && p.z==0;});
    assert(a.count==6 && a.cells[0].x==1 && a.cells[5].x==6);
    auto b=Sponge::collect({31,5,0},[](glm::ivec3 p){return p.x>=32;});
    assert(b.count==Sponge::capacity && b.cells[0]==glm::ivec3(32,5,0));
    std::set<std::array<int,3>> unique;
    for(std::size_t n=0;n<b.count;++n){
        auto q=b.cells[n]-glm::ivec3(31,5,0);
        assert(glm::abs(q).x+glm::abs(q).y+glm::abs(q).z<=Sponge::reach);
        assert(unique.insert({q.x,q.y,q.z}).second);
    }
    auto c=Sponge::collect({0,0,0},[](glm::ivec3 p){return p.x>2;});
    assert(c.count==0);
    auto d=Sponge::collect({-32,10,-33},[](glm::ivec3 p){
        return p==glm::ivec3(-32,10,-32)||p==glm::ivec3(-31,10,-32)||p==glm::ivec3(-31,10,-31);
    });
    assert(d.count==3 && d.cells[2]==glm::ivec3(-31,10,-31));
    for(uint32_t seed=0;seed<256;++seed){
        auto chest=Block_Entity::make(Block_Entity_Type::Chest);
        Ocean_Loot::fill(chest,seed,-99,51,65);
        int sponge=0,other=0,shards=0,crystals=0;
        for(const auto& stack:chest.slots){
            if(stack.type==Block_Types::Wet_Sponge)sponge+=stack.count;
            else if(stack.type==Block_Types::Prismarine_Shard)shards+=stack.count;
            else if(stack.type==Block_Types::Prismarine_Crystals)crystals+=stack.count;
            else if(!stack.is_empty())++other;
        }
        assert(sponge==1 && other>=4 && other<=8 && shards>=4 && shards<=7 && crystals>=5 && crystals<=7);
    }
}
