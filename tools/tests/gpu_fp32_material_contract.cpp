#include "world/generation/Gpu_Fp32_Material.h"
#include <cassert>
#include <algorithm>
#include <iostream>
#include <limits>
int main(){
    using namespace Gpu_Fp32_Material;
    assert(safeOrigin(0,0));assert(safeOrigin(-1024,-1024));
    assert(!safeOrigin(1024,0));assert(!safeOrigin(0,-1025));
    assert(uncertain(0.8401f,0.84f));assert(!uncertain(0.82f,0.84f));
    assert(uncertainDepth(90.01f,90.0f));
    assert(uncertain(std::numeric_limits<float>::quiet_NaN(),0.7f));
    std::array<Gpu_Material_Column,1024> old{};
    std::array<Column,1024> packed{};
    old[0].surface_height=93.99999999;old[0].biome=4;old[0].padding=3;
    old[1].surface_height=-0.00000001;
    assert(encode(old,packed));
    assert(packed[0].exact_height_floor==93 && packed[0].biome==4 && packed[0].padding==3);
    assert(packed[1].exact_height_floor==-1);
    std::array<uint32_t,Gpu_Base_Region::voxels/2> gpu{};
    std::array<uint32_t,Gpu_Base_Region::voxels/2> reference{};
    std::fill(reference.begin(),reference.end(),5u|(5u<<16u));
    auto report=reconcile(gpu,reference);
    assert(report.valid&&report.changed==reference.size());
    report=reconcile(gpu,reference);
    assert(report.valid&&report.changed==0);
    for(size_t i=0;i<reference.size();i+=31){gpu[i]=0xffffu;}
    report=reconcile(gpu,reference);
    assert(report.valid&&report.changed>500);
    reference[171]=0xffffffffu;auto oldGpu=gpu;
    report=reconcile(gpu,reference);
    assert(!report.valid&&gpu==oldGpu);
    assert(sizeof(Gradient)==16&&sizeof(Node)==48&&sizeof(Column)==16);
    std::cout<<"FP32 material ABI/guards/full block reconciliation PASS\n";
}
