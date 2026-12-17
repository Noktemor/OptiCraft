#pragma once
#include <cstddef>
#include <cstdint>
#include <algorithm>

// Separate, non-overlapping streams. The caller owns all buffers; no world
// access, virtual calls, allocation, or ISA-specific instructions in the loops.
#if defined(_MSC_VER)
#define OC_LIGHT_RESTRICT __restrict
#elif defined(__GNUC__) || defined(__clang__)
#define OC_LIGHT_RESTRICT __restrict__
#else
#define OC_LIGHT_RESTRICT
#endif
namespace Light_DOD {
// One resident heightmap contributes to all X/Z columns as two contiguous
// streams. No compressed-grid lookup or branches on chunk ownership here.
inline void merge_opaque_tops(int16_t* OC_LIGHT_RESTRICT top,
                              const int8_t* OC_LIGHT_RESTRICT local,
                              int16_t base_y,size_t count) noexcept {
    for(size_t i=0;i<count;++i){
        const int16_t h=int16_t(base_y+local[i]);
        top[i]=local[i]>=0?std::max(top[i],h):top[i];
    }
}
inline void claim(uint64_t* OC_LIGHT_RESTRICT current,
                  uint64_t* OC_LIGHT_RESTRICT claimed,
                  const uint64_t* OC_LIGHT_RESTRICT s0,const uint64_t* OC_LIGHT_RESTRICT s1,
                  const uint64_t* OC_LIGHT_RESTRICT s2,const uint64_t* OC_LIGHT_RESTRICT s3,
                  unsigned level,size_t count) noexcept {
    const uint64_t m0=0ull-uint64_t(!(level&1u)),m1=0ull-uint64_t(!(level&2u));
    const uint64_t m2=0ull-uint64_t(!(level&4u)),m3=0ull-uint64_t(!(level&8u));
    for(size_t i=0;i<count;++i){
        const uint64_t seeds=(s0[i]^m0)&(s1[i]^m1)&(s2[i]^m2)&(s3[i]^m3);
        const uint64_t bits=(current[i]|seeds)&~claimed[i];
        current[i]=bits;
        claimed[i]|=bits;
    }
}
// Full sky closure for one contiguous slice of a Y plane. The caller
// visits planes top-down; all bits above this slice are already final.
// Only transparent receivers can inherit a level-15 seed from above.
inline void close_sky_down(uint64_t* OC_LIGHT_RESTRICT s0,
                           uint64_t* OC_LIGHT_RESTRICT s1,
                           uint64_t* OC_LIGHT_RESTRICT s2,
                           uint64_t* OC_LIGHT_RESTRICT s3,
                           const uint64_t* OC_LIGHT_RESTRICT transparent,
                           const uint64_t* OC_LIGHT_RESTRICT a0,
                           const uint64_t* OC_LIGHT_RESTRICT a1,
                           const uint64_t* OC_LIGHT_RESTRICT a2,
                           const uint64_t* OC_LIGHT_RESTRICT a3,size_t count) noexcept {
    for(size_t i=0;i<count;++i){
        const uint64_t ray=a0[i]&a1[i]&a2[i]&a3[i]&transparent[i];
        s0[i]|=ray;s1[i]|=ray;s2[i]|=ray;s3[i]|=ray;
    }
}
// Single-word X rows have no cross-word carry. Wider rows have zero X halos.
template<bool MultiWord>
inline uint64_t spread(const uint64_t* OC_LIGHT_RESTRICT current,
                       const uint64_t* OC_LIGHT_RESTRICT transparent,
                       const uint64_t* OC_LIGHT_RESTRICT claimed,
                       uint64_t* OC_LIGHT_RESTRICT next,
                       std::ptrdiff_t row, std::ptrdiff_t plane, size_t count) noexcept {
    uint64_t any=0;
    for(std::ptrdiff_t i=0;i<static_cast<std::ptrdiff_t>(count);++i){
        const uint64_t v=current[i];
        uint64_t adjacent=(v<<1)|(v>>1)|current[i-row]|current[i+row]|current[i-plane]|current[i+plane];
        if constexpr(MultiWord)adjacent|=(current[i-1]>>63)|(current[i+1]<<63);
        next[i]=adjacent&transparent[i]&~claimed[i];
        any|=next[i];
    }
    return any;
}
// A direct sky cell is a lateral seed only when at least one adjacent
// transparent cell is dark. Rows have zero X/Z halos; no wrap across rows.
template<bool MultiWord>
inline void sky_frontier(const uint64_t* OC_LIGHT_RESTRICT direct,
                         const uint64_t* OC_LIGHT_RESTRICT dark,
                         uint64_t* OC_LIGHT_RESTRICT seeds,
                         std::ptrdiff_t row,size_t count) noexcept {
    for(std::ptrdiff_t i=0;i<static_cast<std::ptrdiff_t>(count);++i){
        const uint64_t v=dark[i];
        uint64_t adjacent=(v<<1)|(v>>1)|dark[i-row]|dark[i+row];
        if constexpr(MultiWord)adjacent|=(dark[i-1]>>63)|(dark[i+1]<<63);
        seeds[i]=direct[i]&adjacent;
    }
}
// Dense roof reduction: optical gather is separate from the hot arithmetic.
inline void update_sky_roof(int16_t* OC_LIGHT_RESTRICT top,
                            const uint8_t* OC_LIGHT_RESTRICT open,
                            int16_t y,size_t count) noexcept {
    for(size_t i=0;i<count;++i)top[i]=open[i]?top[i]:std::max(top[i],y);
}
inline uint64_t direct_sky_word(const int16_t* top,int16_t y,unsigned count) noexcept {
    uint64_t mask=0;
    for(unsigned x=0;x<count;++x)mask|=uint64_t(y>top[x])<<x;
    return mask;
}
// Scratch values initially contain the loaded flag (0/1). Convert in place,
// using one height stream per X row, before any propagation is attempted.
inline void seed_sky_row(uint8_t* OC_LIGHT_RESTRICT values,
                         const int* OC_LIGHT_RESTRICT tops,int y,size_t count) noexcept {
    for(size_t i=0;i<count;++i)
        values[i]=uint8_t((unsigned(values[i])&unsigned(y>tops[i]))*15u);
}
inline void add_direct_sky(uint8_t* OC_LIGHT_RESTRICT values,
                           const uint32_t* OC_LIGHT_RESTRICT cutoffs,uint32_t y,size_t count) noexcept {
    for(size_t i=0;i<count;++i)
        values[i]|=uint8_t(0u-unsigned(y>=cutoffs[i]))&240u;
}
inline void sky_plane(uint8_t* OC_LIGHT_RESTRICT out,
                      const uint8_t* OC_LIGHT_RESTRICT packed,
                      const uint8_t* OC_LIGHT_RESTRICT cutoffs,
                      uint8_t y, size_t count) noexcept {
    for(size_t i=0;i<count;++i)
        out[i]=uint8_t((packed[i]&15u)|(uint8_t(0u-unsigned(y>=cutoffs[i]))&240u));
}
// Dense row acceptance: separate gather from the contiguous, vectorizable
// optical/level comparison. The caller intersects the result with its frontier.
inline void block_row_candidates(uint8_t* OC_LIGHT_RESTRICT accepted,
                                const uint8_t* OC_LIGHT_RESTRICT old,
                                const uint8_t* OC_LIGHT_RESTRICT optical,
                                uint8_t level,size_t count) noexcept {
    for(size_t i=0;i<count;++i)
        accepted[i]=uint8_t((old[i]<level)&(optical[i]!=0));
}
// Dense scratch row: update only enabled lanes, with no world lookup or
// branch in the arithmetic loop. Return a mask of actual improvements.
inline uint32_t raise_masked_row(uint8_t* values,uint32_t mask,uint8_t level,unsigned count) noexcept {
    uint8_t changed[32];
    for(unsigned i=0;i<count;++i){
        const uint8_t old=values[i];
        const uint8_t candidate=uint8_t(level & (0u-((mask>>i)&1u)));
        changed[i]=uint8_t(old<candidate);
        values[i]=std::max(old,candidate);
    }
    uint32_t result=0;
    for(unsigned i=0;i<count;++i)result|=uint32_t(changed[i])<<i;
    return result;
}
// Compare the two sides of a seam in SoA form. A level must exceed the
// receiver by at least two; the receiving voxel must be transparent.
inline void face_candidates(uint8_t* OC_LIGHT_RESTRICT ab,uint8_t* OC_LIGHT_RESTRICT ba,
                            const uint8_t* OC_LIGHT_RESTRICT a,const uint8_t* OC_LIGHT_RESTRICT b,
                            const uint8_t* OC_LIGHT_RESTRICT ta,const uint8_t* OC_LIGHT_RESTRICT tb,
                            size_t count) noexcept {
    for(size_t i=0;i<count;++i){
        ab[i]=uint8_t((int(a[i])>int(b[i])+1)&(tb[i]!=0));
        ba[i]=uint8_t((int(b[i])>int(a[i])+1)&(ta[i]!=0));
    }
}
// Optical byte layout: bit 4 transparency, low nibble emission. Separate
// gather from a contiguous XOR/OR reduction, friendly to auto-vectorization.
inline uint8_t optical_difference(const uint8_t* a,const uint8_t* b,size_t count) noexcept {
    uint8_t difference=0;
    for(size_t i=0;i<count;++i)difference|=uint8_t(a[i]^b[i]);
    return difference;
}
// Reduction kernels for the saturated-sky certificate. No branches or
// gathers in the hot comparison loops; SIMD is optional.
inline uint8_t uniform_level_difference(const uint8_t* levels,uint8_t expected,size_t count) noexcept {
    uint8_t difference=0;
    for(size_t i=0;i<count;++i)difference|=uint8_t(levels[i]^expected);
    return difference;
}
inline bool has_intermediate_sky(const uint8_t* levels,size_t count) noexcept {
    unsigned any=0;
    for(size_t i=0;i<count;++i)any|=unsigned((levels[i]!=0)&(levels[i]!=15));
    return any!=0;
}
inline void read_block_levels(uint8_t* OC_LIGHT_RESTRICT out,
                              const uint8_t* OC_LIGHT_RESTRICT packed,size_t count) noexcept {
    for(size_t i=0;i<count;++i)out[i]=packed[i]&15u;
}
inline void pack_block_nibbles(uint8_t* OC_LIGHT_RESTRICT packed,
                               const uint8_t* OC_LIGHT_RESTRICT levels,size_t count) noexcept {
    for(size_t i=0;i<count;++i)packed[i]=uint8_t(levels[2*i]|(levels[2*i+1]<<4));
}
inline void unpack_block_nibbles(uint8_t* OC_LIGHT_RESTRICT levels,
                                 const uint8_t* OC_LIGHT_RESTRICT packed,size_t count) noexcept {
    for(size_t i=0;i<count;++i){levels[2*i]=packed[i]&15;levels[2*i+1]=packed[i]>>4;}
}
inline void merge_block_levels(uint8_t* OC_LIGHT_RESTRICT packed,
                               const uint8_t* OC_LIGHT_RESTRICT levels,size_t count) noexcept {
    for(size_t i=0;i<count;++i)packed[i]=uint8_t((packed[i]&240u)|levels[i]);
}
inline void merge_sky_levels(uint8_t* OC_LIGHT_RESTRICT packed,
                             const uint8_t* OC_LIGHT_RESTRICT levels,size_t count) noexcept {
    for(size_t i=0;i<count;++i)packed[i]=uint8_t((packed[i]&15u)|(levels[i]<<4));
}
inline void uniform_sky_plane(uint8_t* OC_LIGHT_RESTRICT out,
                              const uint8_t* OC_LIGHT_RESTRICT packed,
                              uint8_t sky_bits,size_t count) noexcept {
    for(size_t i=0;i<count;++i)out[i]=uint8_t((packed[i]&15u)|sky_bits);
}
inline void unpack_sky_plane(uint8_t* OC_LIGHT_RESTRICT out,
                            const uint8_t* OC_LIGHT_RESTRICT cutoffs,
                            uint8_t block,uint8_t y,size_t count) noexcept {
    for(size_t i=0;i<count;++i)
        out[i]=uint8_t(block|(uint8_t(0u-unsigned(y>=cutoffs[i]))&240u));
}
}
#undef OC_LIGHT_RESTRICT
