#pragma once
#include <bit>
#include <cstdint>
#include <algorithm>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using uint=uint32_t;using std::min;
#define precise
#define WG_INLINE inline
#define WG_FLOAT_BITS(x) std::bit_cast<uint32_t>(x)
#define WG_BITS_FLOAT(x) std::bit_cast<float>(x)
#include "shared/River_Lake_FP32.inl"
#undef WG_FLOAT_BITS
#undef WG_BITS_FLOAT
#undef precise
#undef WG_INLINE
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
