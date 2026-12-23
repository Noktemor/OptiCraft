#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
    constexpr int sea=63;constexpr uint16_t water=7,land=1;
    auto height=[](int,int){return 100;};
    auto material=[](int x,int z){return uint16_t(((x+z)%13+13)%13<3?water:land);};
    auto detail=[&](int x,int z,int){return std::pair{height(x,z),material(x,z)};};
    auto base=build_far_horizon(0,0,height,material,sea,water,{},detail);
    assert(base&&base->coveredColumns==250000);
    Far_Horizon_Cell edge{};edge.detailN=8;edge.detailHeight.fill(100);edge.detailMaterial.fill(land);
    edge.detailMaterial[7]=water;
    assert(far_inland_refine_mask(edge,sea,water)==((uint64_t{3}<<6)|(uint64_t{3}<<14)));
    edge.detailMaterial.fill(land);edge.detailMaterial[0]=water;
    assert(far_inland_refine_mask(edge,sea,water)==0x303);
    auto validate=[&](const auto& f,const auto& sampler){
        uint32_t checked=0,queries=0,forward=0;
        for(const auto& c:f->cells){
            const int d=far_horizon_distance(0,0,c.x,c.z,c.w,c.d);
            if(d<8||d>=16||c.detailN!=16)continue;
            assert(c.w==1&&c.d==1&&c.fineOffset!=UINT32_MAX);
            auto coarse=c;coarse.detailN=8;
            assert(f->riverMasks.size()==f->cells.size());
            const uint64_t mask=f->riverMasks[&c-f->cells.data()];
            const uint64_t minimum=far_inland_refine_mask(coarse,sea,water);
            assert(mask&&(mask&minimum)==minimum);
            if(far_refinement_facing_rank(c,0,0,1)==2)forward+=256;
            for(int z=0;z<16;++z)for(int x=0;x<16;++x){
                const auto& v=f->fineSamples[c.fineOffset+z*16+x];
                const size_t j=size_t(z/2)*8+x/2;
                if(mask&(uint64_t{1}<<j)){
                    auto expected=sampler(c.x*32+2*x+1,c.z*32+2*z+1,2);
                    assert(v.height==expected.first&&v.material==expected.second);++queries;
                } else assert(v.height==c.detailHeight[j]&&v.material==c.detailMaterial[j]);
                ++checked;
            }
        }
        assert(checked==f->riverSamples&&queries==f->riverSampleQueries);
        return forward;
    };
    auto f=refine_far_surface(base,0,0,detail);
    assert(f&&f->riverSamples>0&&f->riverSampleQueries<=far_inland_detail_budget&&f->riverSamples<=far_inland_detail_budget*3);
    validate(f,detail);
    auto again=refine_far_surface(base,0,0,detail,{},f);
    assert(again&&again->riverSamples==f->riverSamples&&again->riverReusedSamples==again->riverSamples&&again->riverReusedQueries==again->riverSampleQueries);
    auto moving=refine_far_surface(base,0,0,detail,{},nullptr,true,96000,nullptr,nullptr,nullptr,1);
    assert(moving&&moving->riverSampleQueries>0&&moving->riverSampleQueries<=far_inland_motion_budget&&moving->riverSamples<=far_inland_motion_budget*3);
    assert(validate(moving,detail)==moving->riverSamples);
    auto movingAgain=refine_far_surface(base,0,0,detail,{},moving,true,96000,nullptr,nullptr,nullptr,1);
    assert(movingAgain&&movingAgain->riverSamples==moving->riverSamples&&movingAgain->riverReusedSamples==moving->riverSamples&&movingAgain->riverReusedQueries==movingAgain->riverSampleQueries);
    auto low=refine_far_surface(base,0,0,detail,{},nullptr,true,64000);
    assert(low&&!low->riverSamples);
    auto pressured=refine_far_surface(base,0,0,detail,{},moving,true,64000,nullptr,nullptr,nullptr,1);
    assert(pressured&&pressured->riverSampleQueries<=far_inland_pressure_budget&&pressured->riverSamples==pressured->riverReusedSamples);
    auto quiet=[&](int,int,int){return std::pair{100,land};};
    auto dry=build_far_horizon(0,0,height,[&](int,int){return land;},sea,water,{},quiet);
    auto dryFine=refine_far_surface(dry,0,0,quiet);
    assert(dryFine&&!dryFine->riverSamples);
    auto fewMat=[](int x,int z){return uint16_t(x>=8*32&&x<8*32+3&&z>=0&&z<32?water:land);};
    auto few=[&](int x,int z,int){return std::pair{100,fewMat(x,z)};};
    auto fewBase=build_far_horizon(0,0,height,fewMat,sea,water,{},few);
    auto fewFine=refine_far_surface(fewBase,0,0,few);
    assert(fewFine&&fewFine->riverSamples>0&&fewFine->riverSampleQueries==fewFine->riverSamples);
    validate(fewFine,few);
    auto thinMat=[](int x,int){return uint16_t(((x%32+32)%32>=8&&(x%32+32)%32<=10)?water:land);};
    auto thin=[&](int x,int z,int){return std::pair{100,thinMat(x,z)};};
    auto thinBase=build_far_horizon(0,0,height,thinMat,sea,water,{},thin);
    auto thinFine=refine_far_surface(thinBase,0,0,thin);
    assert(thinFine&&thinFine->riverSamples>0);
    validate(thinFine,thin);
    if(far_inland_mask_enabled())assert(thinFine->riverSamples>thinFine->riverSampleQueries*2);
    std::cout<<"full "<<f->riverSamples<<" queries "<<f->riverSampleQueries<<" reused "<<again->riverReusedSamples
        <<" moving "<<moving->riverSamples<<" queries "<<moving->riverSampleQueries<<" thin "<<thinFine->riverSamples
        <<" queries "<<thinFine->riverSampleQueries<<" exact selected samples, unchanged coarse and bounded fallback\n";
}
