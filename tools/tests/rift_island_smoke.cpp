// Rift island topology regression. Runs the exact canonical FP32 CPU/GLSL
// dimension geometry with bounded synthetic noise; does not need a GPU.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <vector>
using uint = uint32_t;
using std::max;
using std::min;
static uint floatBitsToUint(float f) { return std::bit_cast<uint>(f); }
static float uintBitsToFloat(uint x) { return std::bit_cast<float>(x); }
struct vec3 { float x, y, z; };

class RiftShapeHarness {
    // Controlled bounded noise verifies geometric invariants independently of
    // the particular climate/noise table and world seed.
    float dimensionNoise2(int field, float x, float z) const {
        return std::sin(x * (field == 0 ? 1.1f : .75f) + z * .41f) * .78f;
    }
    float dimensionNoise3(int, vec3) const { return 0.f; }
public:
#define precise
#define WG_DIM_IDS const std::array<uint,20>& ids
#include "world/generation/shared/Dimension_FP32.inl"
#undef WG_DIM_IDS
#undef precise
};

int main() {
    RiftShapeHarness gen;
    std::size_t scenarios = 0;
    for (uint seed : {0u, 1u, 57u, 123456u, 0xFFFFFFFFu}) {
        for (int ai = 0; ai < 72; ++ai) {
            const double a = 2.0 * std::numbers::pi * ai / 72.0;
            const auto sample = [&](int r) {
                const int x = static_cast<int>(std::lround(r * std::cos(a)));
                const int z = static_cast<int>(std::lround(r * std::sin(a)));
                return gen.dimensionEndShape(x, z, seed);
            };
            // Every heading crosses the expanded central landmass.
            assert(sample(260).island != 0u);
            // The central shoreline lies within the requested 200..400 range.
            assert(sample(355).island == 0u);
            for (int r : {400, 450, 500, 600, 700, 800, 900, 995}) {
                const auto s = sample(r);
                assert(s.island == 0u);
                assert(s.pillar < 0);
                ++scenarios;
            }
        }
        // Check the inner boundary of the 1000-block limit, including negatives.
        for (int z = -1000; z <= 1000; z += 37) {
            for (int x = -1000; x <= 1000; x += 37) {
                const int64_t d2 = int64_t(x) * x + int64_t(z) * z;
                if (d2 <= 1000000 && d2 >= 400 * 400) {
                    const auto s = gen.dimensionEndShape(x, z, seed);
                    assert(s.island == 0u && s.pillar < 0);
                    ++scenarios;
                }
            }
        }
    }
    // External islands have not been inadvertently disabled beyond the exclusion zone.
    bool found_outer = false;
    for (int z = -1400; z <= 1400 && !found_outer; z += 20)
        for (int x = -1400; x <= 1400 && !found_outer; x += 20) {
            if (int64_t(x)*x + int64_t(z)*z <= 1080LL*1080LL) continue;
            found_outer = gen.dimensionEndShape(x, z, 123456u).island != 0u;
        }
    assert(found_outer);
    std::cout << "Rift island layout: PASS " << scenarios
              << " empty-belt samples, 5 seeds, 72 headings, external islands verified\n";
}
