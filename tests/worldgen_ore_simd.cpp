#include "world/generation/Gpu_Noise_Export.h"
#include "world/generation/OpenSimplex_FP32.h"
#include <array>
#include <cassert>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>

int main() {
    const std::unique_ptr<OpenSimplexEnv, decltype(&freeOpenSimplexEnv)>
        env(initOpenSimplex(), freeOpenSimplexEnv);
    assert(env);
    constexpr std::array<uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
    bool avx2_active=false;
    unsigned pairs=0;
    uint64_t digest=UINT64_C(14695981039346656037);
    for (unsigned seed : {0u, 42u, 1052820792u, 0x7fffffffu}) {
        const std::unique_ptr<OpenSimplexGradients, decltype(&freeOpenSimplexGradients)>
            gradients(newOpenSimplexGradients(env.get(), seed), freeOpenSimplexGradients);
        Gpu_Noise_Tables tables;
        assert(export_noise_tables(env.get(), gradients.get(), tables));
        Worldgen_FP32::Kernel kernel;
        assert(kernel.initialize(tables));
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
        assert(kernel.canPairMaterials() == bool(__builtin_cpu_supports("avx2")));
#endif
        avx2_active = avx2_active || kernel.canPairMaterials();
        std::mt19937 rng(seed+621);
        const auto compare = [&](int x,int y,int z,int d0,int d1,uint32_t b0,uint32_t b1) {
            const uint32_t v0=kernel.sharedMaterial(x,y,z,d0,b0,ids);
            const uint32_t v1=kernel.sharedMaterial(x+1,y,z,d1,b1,ids);
            assert(kernel.materialCpu(x,y,z,d0,b0,ids)==v0);
            assert(kernel.materialCpu(x+1,y,z,d1,b1,ids)==v1);
            assert((kernel.materialCpuPair(x,y,z,d0,d1,b0,b1,ids)==std::array<uint32_t,2>{v0,v1}));
            digest=(digest^v0)*UINT64_C(1099511628211);
            digest=(digest^v1)*UINT64_C(1099511628211);
            ++pairs;
        };
        for (int i=0;i<65536;++i) {
            const int x=int(rng()%1000000)-500000, y=int(rng()%672)-160, z=int(rng()%1000000)-500000;
            const int d0=int(rng()%320), d1=int(rng()%320);
            const uint32_t b0=rng()%18, b1=rng()%18;
            compare(x,y,z,d0,d1,b0,b1);
        }
        for (int d : {4, 5, 89, 90, 249, 250}) {
            for (int dx=-5;dx<=5;++dx) {
                compare(dx-32768,-128,-32768,d,d+1,4,1);
                compare(dx+32768, 319, 32768,d+1,d,1,4);
            }
        }
        // Проверить откат к скалярному ядру для допустимой, но неупаковываемой таблицы.
        tables.nodes.front().delta[0] += .125;
        assert(kernel.initialize(tables));
        assert(!kernel.canPairMaterials());
        for (int x=-32;x<32;++x)
            compare(x,-49,x+17,92,215,4,7);
    }
    std::printf("Worldgen ore parity: %s; pairs=%u; digest=%016" PRIx64 "\n",
                avx2_active ? "AVX2 and scalar" : "scalar",pairs,digest);
}
