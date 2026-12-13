#include "physics/Web_Contact.h"
#include "world/structures/Mine_Layout.h"
#include <cassert>
#include <map>
#include <tuple>
int main(){
    using B=Block_Types;
    using namespace Web_Contact;
    const auto read=[](int x,int y,int z)->std::optional<B>{
        if(z!=8)return {};
        return x==5&&y==421?block:B::Air;
    };
    assert(inside(5,8,420.8f,1.8f,read));
    assert(!inside(5,8,422.0f,1.8f,read));
    assert(descending_into(5,8,423.f,420.4f,read)==421.97f);
    assert(!descending_into(5,9,423.f,420.4f,read));
    assert(!descending_into(5,8,420.f,420.4f,read));
    assert(vertical(-38.f)==-.65f&&vertical(5.f)==1.3f&&vertical(.4f)==.4f);
    for(unsigned seed:{1u,123u,92101u,0xffffffffu}){
        const auto a=make_mine_layout(seed),b=make_mine_layout(seed);
        assert(a.blocks.size()==b.blocks.size()&&a.tile_offsets==b.tile_offsets);
        using Key=std::tuple<int,int,int>;
        std::map<Key,B> grid;
        std::vector<Mine_Block> webs;
        for(size_t i=0;i<a.blocks.size();++i){
            const auto v=a.blocks[i],u=b.blocks[i];
            assert(v.x==u.x&&v.y==u.y&&v.z==u.z&&v.type==u.type);
            assert(grid.emplace(Key{v.x,v.y,v.z},v.type).second);
            if(v.type==block)webs.push_back(v);
        }
        assert(!webs.empty()&&webs.size()<120);
        for(const auto& v:webs){
            assert(v.y==a.lower_y+1||v.y==a.upper_y+1);
            const auto below=Key{v.x,v.y-1,v.z};
            assert(grid.at(below)==B::Spruce_Planks);
            const auto beam=[&](int x,int z){const auto it=grid.find({x,v.y,z});return it!=grid.end()&&it->second==B::Spruce_Log;};
            assert(beam(v.x-1,v.z)||beam(v.x+1,v.z)||beam(v.x,v.z-1)||beam(v.x,v.z+1));
        }
        for(const auto& v:a.chests){
            const auto key=Key{v.x,v.y,v.z};
            assert(grid.at(key)==B::Chest);
        }
    }
}
