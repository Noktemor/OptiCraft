#include "world/structures/Beacon_Logic.h"
#include "world/blocks/Resident_Tick_Index.h"
#include <cassert>

int main(){
    using namespace Beacon_Logic;
    const auto iron=static_cast<Block_Types>(257);
    const auto gold=static_cast<Block_Types>(258);
    const auto copper=static_cast<Block_Types>(259);
    int depth=0,hole=0,calls=0;
    const auto read=[&](int x,int y,int z){
        ++calls;
        return -y>depth||(-y==hole&&x==z&&x==0)?Block_Types::Air:
            (x>0?iron:z>0?gold:copper);
    };
    for(depth=0;depth<=layer_count;++depth){
        calls=0;assert(layers(read)==depth);
        assert(calls<=9+25+49+81);
    }
    depth=4;hole=2;assert(layers(read)==1);
    hole=3;assert(layers(read)==2);
    hole=1;assert(layers(read)==0);
    assert(!mineral(Block_Types::Iron_Ore)&&!mineral(Block_Types::Stone));
    for(int i=1;i<=4;++i){
        const float r=float(range(i));
        assert(in_range(glm::vec3(r+.5f,.5f,.5f),{},i));
        assert(!in_range(glm::vec3(r+.6f,.5f,.5f),{},i));
    }
    assert(!in_range(glm::vec3(.5f),{},0));
    assert(focus(2,2)==0&&focus(2,3)==2&&focus(255,4)==0);
    int entity=3;
    Resident_Tick_Index<int> index;
    index.insert({-1,1,2},{-32,37,64},entity,false);
    unsigned n=0;
    auto visit=[&](const auto& p,const auto& e){assert(p[0]==-32&&e==3);++n;};
    index.visit_chunk({-1,1,2},visit);assert(n==0);
    index.set_resident({-1,1,2},true);index.visit_chunk({-1,1,2},visit);assert(n==1);
    index.visit_chunk({0,1,2},visit);assert(n==1);
    index.erase({-1,1,2},{-32,37,64});index.visit_chunk({-1,1,2},visit);assert(n==1);
}
