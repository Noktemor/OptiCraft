#include "entities/animals/Sheep_Grazing.h"
#include <cassert>
#include <cmath>

int main(){
    using namespace Sheep_Grazing;
    static_assert(growth_after_bite(120.f)==60.f&&growth_after_bite(23.f)==0.f);
    assert(std::abs(adult_opportunity-(1.f-std::pow(.999,20)))<1e-6);
    assert(std::abs(lamb_opportunity-(1.f-std::pow(.98,20)))<1e-6);
    using B=Block_Types;
    using V=glm::ivec3;
    const V feet{31,64,32},under=feet-V(0,1,0);
    using Sheep_Grazing::Plan;
    std::optional<B> ground=B::Grass,plant=B::Air;
    const auto get=[&](V where)->std::optional<B>{
        if(where==feet)return plant;
        if(where==under)return ground;
        return {};
    };
    const Plan turf{under,B::Grass,B::Dirt},leaf{feet,B::Tall_Grass,B::Air};
    assert(Sheep_Grazing::plan(feet,get)==turf);
    plant=B::Tall_Grass;assert(Sheep_Grazing::plan(feet,get)==leaf);
    plant=B::Rose;assert(!Sheep_Grazing::plan(feet,get));
    plant=B::Water;assert(!Sheep_Grazing::plan(feet,get));
    plant=B::Air;ground=B::Stone;assert(!Sheep_Grazing::plan(feet,get));
    ground={};plant=B::Tall_Grass;assert(!Sheep_Grazing::plan(feet,get));
    ground=B::Grass;plant={};assert(!Sheep_Grazing::plan(feet,get));
}
