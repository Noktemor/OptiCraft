#include "world/chunks/Orgasm_Far_Voxel.h"
#include "rendering/vulkan/entities/FarItemVertex.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 using OptiCraft::Vulkan::FarItemVertex;
 assert(far_water_depth_band(-1)==0&&far_water_depth_band(0)==0);
 assert(far_water_depth_band(1)==1&&far_water_depth_band(3)==2&&far_water_depth_band(6)==3);
 assert(far_water_depth_band(11)==4&&far_water_depth_band(20)==5&&far_water_depth_band(36)==6);
 assert(far_water_light_tag(0)==256);
 for(uint8_t b=1;b<=6;++b)assert(FarItemVertex::unpack(FarItemVertex::pack(0,1,0,far_water_light_tag(b)))[3]==320.f+b);
 Far_Horizon_Frame f;f.centerX=-240;f.centerZ=200;f.sea=63;f.waterId=7;
 Far_Horizon_Cell c;c.x=-80;c.z=120;c.w=16;c.d=16;c.detailN=4;
 for(int i=0;i<16;++i){c.detailHeight[i]=int16_t(i<8?61:23);c.detailMaterial[i]=1;}
 // Test a real sampled 4x4 far cell, same water surface, two depth classes.
 std::array<Far_Voxel_Patch,16> grid{};
 for(int j=0;j<4;++j)for(int i=0;i<4;++i){
    auto p=far_voxel_patch(f,c,i,j);assert(p.water&&p.top==63.875f&&p.material==7);
    assert(p.waterDepth==(far_water_depth_enabled()?(j<2?1:6):0));grid[j*4+i]=p;
 }
 size_t area=0;const auto tops=far_voxel_greedy_tops(grid,4,[&](auto p,int w,int d){area+=p.w*p.d*w*d;});
 assert(area==512u*512u&&tops==(far_water_depth_enabled()?2u:1u));
 c.detailHeight[0]=90;c.detailMaterial[0]=7;
 auto inland=far_voxel_patch(f,c,0,0);assert(inland.water&&inland.top==90.875f&&inland.waterDepth==0);
 c.detailMaterial[0]=1;auto dry=far_voxel_patch(f,c,0,0);assert(!dry.water&&dry.waterDepth==0);
 std::cout<<"depth bins, packed tags, inland unspecified and exact top coverage PASS "<<tops<<"\n";
}
