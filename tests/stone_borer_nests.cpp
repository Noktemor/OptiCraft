#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/structures/Dungeon_Layout.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <set>
#include <tuple>
int main(){
    using B=Block_Types;
    using K=std::tuple<int,int,int>;
    static_assert(static_cast<int>(B::Stone)==5);
    static_assert(static_cast<int>(B::Infested_Stone)==1256);
    unsigned infested=0, nests=0;
    for(uint32_t seed=0;seed<200;++seed){
        const auto a=make_dungeon_layout(seed);
        const auto b=make_dungeon_layout(seed);
        assert(a.rooms.size()>=5);
        assert(a.stone_borer_nest_count==b.stone_borer_nest_count);
        assert(a.stone_borer_nest_count==0||a.stone_borer_nest_count==2||a.stone_borer_nest_count==3);
        infested+=a.stone_borer_nest_count>0;
        nests+=a.stone_borer_nest_count;
        std::array<B,55*6*55> cells{};
        auto at=[&](int x,int y,int z)->B&{ return cells[(z*6+y)*55+x]; };
        for(const auto& block:a.blocks){
            assert(block.type!=B::Infested_Stone);
            at(block.x,block.y,block.z)=block.type;
        }
        std::set<K> seen;
        for(unsigned i=0;i<a.stone_borer_nest_count;++i){
            const auto& p=a.stone_borer_nests[i];
            const auto& q=b.stone_borer_nests[i];
            assert(p.x==q.x&&p.y==q.y&&p.z==q.z&&p.type==q.type);
            assert(seen.emplace(p.x,p.y,p.z).second);
            assert(p.type==B::Infested_Stone&&p.y==1&&at(p.x,1,p.z)==B::Stone);
            bool exposed=false;
            for(auto [dx,dz]:{std::pair{-1,0},std::pair{1,0},std::pair{0,-1},std::pair{0,1}}){
                const int x=p.x+dx,z=p.z+dz;
                for(unsigned r=0;r<2;++r){
                    const auto& room=a.rooms[r];
                    if(std::abs(x-room.x)<=room.radius_x&&std::abs(z-room.z)<=room.radius_z&&
                       at(x,0,z)!=B::Air&&at(x,1,z)==B::Air&&at(x,2,z)==B::Air) exposed=true;
                }
            }
            assert(exposed);
        }
    }
    assert(infested>40&&infested<100);
    std::cout<<infested<<" of 200 dungeon plans; "<<nests<<" accessible nests\n";
}
