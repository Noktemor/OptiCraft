#pragma once

#include <algorithm>

// Square X/Z residency window. Every column within the horizontal render distance
// has the SAME vertical range (the configured vertical distance, clipped to the
// physical world bounds by the caller). Never taper Y with horizontal distance:
// the old rule reduced the farthest columns to *one Y chunk at the player's height*,
// cutting mountaintops, water and caves into floating horizontal strips.
// The separate vertical-distance setting remains a memory/streaming safety limit;
// full-world Y at large X/Z radii would request hundreds of thousands of chunks.
namespace Chunk_Stream_Window {
    constexpr int vertical_half(int /*horizontal_radius*/, int requested_half,
                                int /*horizontal_ring*/) noexcept {
        return requested_half;
    }

    constexpr bool wanted(int horizontal_radius, int requested_half,
                          int dx, int dy, int dz) noexcept {
        return dx <= horizontal_radius && dz <= horizontal_radius &&
               dy <= requested_half;
    }
}
