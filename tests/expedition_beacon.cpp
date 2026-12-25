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
    assert(focus(2,1)==0&&focus(2,2)==2&&focus(255,4)==0);
    assert(focus(3,1)==3&&focus(4,2)==0&&focus(4,3)==4);
    for(int tier=1;tier<=4;++tier){
        int configurations=0;
        for(unsigned id=0;id<5;++id)for(auto extra:{Secondary::None,Secondary::Regeneration,Secondary::Upgrade}){
            if(!valid_choice(id,extra,tier))continue;
            const auto meta=configuration(id,extra);assert(configured(meta)&&focus(meta,tier)==id&&secondary(meta,tier)==extra);
            ++configurations;
        }
        assert(configurations==(tier==1?2:tier==2?4:tier==3?5:15));
        assert(effect_seconds(tier)==9+2*tier);
    }
    assert(configured(16)&&secondary(16,4)==Secondary::None&&!regeneration(16,4));
    assert(!configured(24)&&!configured(31));
    assert(!configured(unconfigured)&&selected_power(unconfigured,4)==no_power&&!regeneration(unconfigured,4));
    assert(configured(0)&&selected_power(0,1)==0&&selected_power(4,1)==no_power&&selected_power(4,3)==4);
    assert(upgraded(11,4)&&!regeneration(11,4)&&!upgraded(11,3));
    assert(regeneration(3,4)&&!regeneration(3,3));
    assert(in_range(glm::vec3(20.5f,100.5f,20.5f),{},1));
    assert(!in_range(glm::vec3(20.6f,100.5f,.5f),{},1));
    assert(in_range(glm::vec3(.5f,-19.5f,.5f),{},1)&&!in_range(glm::vec3(.5f,-19.6f,.5f),{},1));
    assert(payment(Block_Types::Diamond)&&payment(Block_Types::Emerald)&&!payment(Block_Types::Stone));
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
