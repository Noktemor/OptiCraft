#pragma once
#include <cstdint>
#include <array>

// Version 2 material-field contract (PRESERVED for existing V2 worlds).
// New worlds use V3 with the original OpenSimplex2S ore distribution.
// EXACT 32-bit unsigned arithmetic, no
// floating point, no FMA, no 64-bit shader operations. This is independent of
// the pre-existing OpenSimplex climate/river/cave worldgen (legacy version 1).
// The GLSL counterpart is assets/vulkan_shaders/fixed_worldgen_material.glsl.
namespace Fixed_Worldgen_Material {
inline constexpr uint32_t version=2u;
inline constexpr uint32_t salt_ore=0x531f8421u;
inline constexpr uint32_t salt_copper=0xc03375e7u;
inline constexpr uint32_t salt_lapis=0x4b17f33du;
inline constexpr uint32_t salt_coal=0x91517de7u;

inline uint32_t mix(uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
inline uint32_t lattice(int32_t x,int32_t y,int32_t z,uint32_t seed,uint32_t salt) noexcept {
    // Pre-mix independent coordinate channels, avalanche ONCE per corner.
    // Four mixes -> one mix is safe because the lattice hash is not used by V1.
    uint32_t h=(seed^salt) ^ uint32_t(x)*0x9e3779b9u
                           ^ uint32_t(y)*0x85ebca6bu
                           ^ uint32_t(z)*0xc2b2ae35u;
    return mix(h)>>16u;
}
inline int32_t floor_div32(int32_t x) noexcept {
    // / 32 rounds towards zero in both C++ and GLSL. Avoid signed overflow.
    int32_t q=x/32;
    return q-(x<0 && (uint32_t(x)&31u)!=0u ? 1:0);
}
inline uint32_t fade(uint32_t r) noexcept {
    // r in [0,31] => t in Q8. All intermediate values fit uint32.
    const uint32_t t=r*8u;
    return (t*t*(768u-2u*t)+32768u)>>16u;
}
inline uint32_t lerp(uint32_t a,uint32_t b,uint32_t t) noexcept {
    return (a*(256u-t)+b*t+128u)>>8u;
}
inline uint32_t noise3(int32_t x,int32_t y,int32_t z,uint32_t seed,uint32_t salt) noexcept {
    const int32_t ix=floor_div32(x),iy=floor_div32(y),iz=floor_div32(z);
    const uint32_t fx=fade((uint32_t(x)&31u));
    const uint32_t fy=fade((uint32_t(y)&31u));
    const uint32_t fz=fade((uint32_t(z)&31u));
    const uint32_t a=lerp(lattice(ix,iy,iz,seed,salt),lattice(ix+1,iy,iz,seed,salt),fx);
    const uint32_t b=lerp(lattice(ix,iy+1,iz,seed,salt),lattice(ix+1,iy+1,iz,seed,salt),fx);
    const uint32_t c=lerp(lattice(ix,iy,iz+1,seed,salt),lattice(ix+1,iy,iz+1,seed,salt),fx);
    const uint32_t d=lerp(lattice(ix,iy+1,iz+1,seed,salt),lattice(ix+1,iy+1,iz+1,seed,salt),fx);
    return lerp(lerp(a,b,fy),lerp(c,d,fy),fz);
}
// All IDs are supplied in the same order as the Vulkan push constant.
// Depth is an INTEGER height-floor difference, not a float rounded near a threshold.
inline uint32_t material(int32_t x,int32_t y,int32_t z,int32_t depth,
                         uint32_t biome,uint32_t seed,const std::array<uint32_t,10>& ids) noexcept {
    if(depth<=4)return 0u; // caller handles surface and mantle
    const uint32_t ore=noise3(x,y,z,seed,salt_ore);
    if(depth>=250)return ore>55049u?ids[2]:(ore>49807u?ids[3]:ids[1]);
    if(depth>=90 && ore>59965u)return ids[3];
    if(depth>=90 && ore>56360u)return ids[4];
    if(noise3(x,y,z,seed,salt_copper)>56360u)return ids[5];
    if(depth>=90){
        if(noise3(x,y,z,seed,salt_lapis)>57671u)return ids[6];
        if(noise3(x,y,z,seed,salt_coal)>52428u)return ids[7];
        return ore>48496u?ids[8]:ids[0];
    }
    if(noise3(x,y,z,seed,salt_coal)>52428u)return ids[7];
    if(noise3(x,y,z,seed,salt_lapis)>60292u)return ids[6];
    return ore>53739u?ids[8]:(ore>45875u && biome==4u?ids[9]:ids[0]);
}
}
