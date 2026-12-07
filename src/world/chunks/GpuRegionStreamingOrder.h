#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <tuple>

// Locality-aware column admission order for autonomous GPU worldgen.
// The nearest eight X/Z rings keep exact distance priority. Beyond them,
// groups of four rings share a priority band, allowing the 256x256-block
// regional Vulkan height/river cache to serve several columns in succession.
// This is an ORDERING policy only: no block, LOD, visibility or ownership
// decision is changed. Its inputs are chunk coordinates, not world blocks.
struct GpuRegionStreamingOrder final {
    static constexpr int regionSideChunks = 8; // region origin: floor(chunk/8)*256 blocks
    static constexpr int nearRadius = 8;
    static constexpr int outerBandWidth = 4;

    static constexpr int floorDiv(int n, int d) noexcept {
        return n / d - ((n % d < 0) ? 1 : 0);
    }
    static constexpr int region(int chunk) noexcept {
        return floorDiv(chunk, regionSideChunks);
    }
    static constexpr int ring(int cx, int cz, int playerX, int playerZ) noexcept {
        return std::max(std::abs(cx-playerX), std::abs(cz-playerZ));
    }
    static constexpr int band(int ringDistance) noexcept {
        return ringDistance <= nearRadius ? ringDistance
            : nearRadius + (ringDistance - nearRadius - 1) / outerBandWidth + 1;
    }
    static constexpr int closestInRegion(int regionCoord, int playerCoord) noexcept {
        const int first = regionCoord * regionSideChunks;
        const int last = first + regionSideChunks - 1;
        return std::max({first-playerCoord, playerCoord-last, 0});
    }
    // The region-nearness tie breaker prevents large detours to distant
    // quadrants inside a band. The fixed region coordinates keep sorting
    // deterministic regardless of insertion order.
    static auto key(int cx, int cz, int priority, int playerX, int playerZ) noexcept {
        const int rx=region(cx), rz=region(cz);
        const int localRing=ring(cx,cz,playerX,playerZ);
        if(localRing<=nearRadius) {
            // Preserve the old exact section priority for the closest columns.
            return std::tuple{band(localRing),0,0,0,priority,cx,cz};
        }
        const int regionDistance=std::max(closestInRegion(rx,playerX),closestInRegion(rz,playerZ));
        return std::tuple{band(localRing),regionDistance,rx,rz,priority,cx,cz};
    }
};
