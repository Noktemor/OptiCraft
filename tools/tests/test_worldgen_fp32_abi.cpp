#include "world/generation/Gpu_Climate_Data.h"
#include "world/generation/Gpu_Layer_Data.h"
#include "world/generation/Gpu_Cave_Data.h"
#include "world/generation/Gpu_Fp32_Material.h"
#include "rendering/vulkan/worldgen/GpuColumnMaterialPlan.h"
#include <array>
#include <bit>
#include <cassert>
#include <climits>
#include <iostream>
#include <type_traits>
#include <vector>

int main(){
    using C=Gpu_Climate_Dispatch;
    using V=Gpu_Cave_Dispatch;
    static_assert(sizeof(C::Raw)==32 && sizeof(C::Terrain)==32);
    static_assert(sizeof(Gpu_Climate_Tables::Gradient)==16);
    static_assert(sizeof(Gpu_Climate_Tables::Lattice)==32);
    static_assert(offsetof(Gpu_Climate_Tables::Lattice,x)==16);
    static_assert(sizeof(Gpu_Layer_Dispatch::Layer)==16);
    static_assert(offsetof(Gpu_Layer_Dispatch::Layer,biome)==4);
    static_assert(sizeof(V::Gradient)==16 && sizeof(V::Lattice)==32);
    static_assert(sizeof(V::Stamp)==32 && offsetof(V::Stamp,type)==20);
    static_assert(sizeof(Gpu_Fp32_Material::Column)==16);
    static_assert(sizeof(Gpu_Fp32_Material::Node)==48);
    static_assert(std::is_same_v<decltype(C::Terrain{}.height),float>);
    static_assert(std::is_same_v<decltype(V::Stamp{}.rxz),float>);

    using P=OptiCraft::Vulkan::GpuColumnMaterialPlan;
    P::Limits l{true,65535,65535,1,1024,1024,8,8,128,128ull<<20,256};
    std::array<int32_t,1> levels{0};
    std::array<uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
    P p{};
    assert(P::makePrepared(0,0,levels,-256,1024,ids,128,l,p));
    assert(p.bytes[size_t(P::Resource::Columns)]==1024*16);
    assert(p.bytes[size_t(P::Resource::OreGradients)]==2048*16);
    assert(p.bytes[size_t(P::Resource::OreLattice)]==128*48);
    assert(!Gpu_Fp32_Material::safeOrigin(INT_MAX,0));
    assert(Gpu_Fp32_Material::safeOrigin(-1024,0));

    Gpu_Noise_Tables tables{};
    tables.nodes.resize(1);
    tables.nodes[0].delta[0]=0.25;
    tables.nodes[0].next[0]=-1;
    std::array<Gpu_Fp32_Material::Gradient,2048> gradients{};
    std::vector<Gpu_Fp32_Material::Node> nodes{};
    assert(Gpu_Fp32_Material::encode(tables,gradients,nodes));
    assert(nodes.size()==1 && nodes[0].dx==0.25f && nodes[0].next[0]==-1);

    std::array<Gpu_Material_Column,1024> columns{};
    columns[0]={65.999999999,4,3};
    columns[1]={-1.000000001,7,1};
    std::array<Gpu_Fp32_Material::Column,1024> packed{};
    assert(Gpu_Fp32_Material::encode(columns,packed));
    assert(packed[0].exact_height_floor==65);
    assert(packed[1].exact_height_floor==-2);
    // Exact integer height is NOT reconstructed from rounded FP32.
    assert(static_cast<int>(packed[0].height)==66);

    std::vector<uint32_t> reference(Gpu_Base_Region::voxels/2,7);
    std::vector<uint32_t> observed=reference;
    observed[0]=19;observed.back()=11;
    auto r=Gpu_Fp32_Material::reconcile(observed,reference);
    assert(r.valid && r.changed==2 && observed==reference);
    reference[5]=0xffff;
    const auto before=observed;
    r=Gpu_Fp32_Material::reconcile(observed,reference);
    assert(!r.valid && observed==before);
    std::cout<<"Unified FP32 host std430 ABI, quantization and full-word oracle PASS\n";
}
