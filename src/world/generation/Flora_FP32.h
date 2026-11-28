#pragma once
#include <glm/glm.hpp>
#include <functional>
#include <cstdint>
namespace Worldgen_FP32 {
class Flora {
 using uint=uint32_t;using uvec2=glm::uvec2;using uvec4=glm::uvec4;
 using Biome=std::function<uint32_t(int,int)>;
 Biome biome_;
 uint floraBiome(int x,int z){return biome_(x,z);}
 static void umulExtended(uint x,uint y,uint& hi,uint& lo){uint64_t v=uint64_t(x)*y;hi=uint(v>>32u);lo=uint(v);}
public:
 explicit Flora(Biome biome):biome_(std::move(biome)){}
#define WG_FLORA_CONST static constexpr
#define WG_FLORA_ARRAY(...) {__VA_ARGS__}
#define WG_INOUT(T) T&
#define precise
#include "shared/Flora_FP32.inl"
#undef precise
#undef WG_FLORA_CONST
#undef WG_FLORA_ARRAY
#undef WG_INOUT
};
}
