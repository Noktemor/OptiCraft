#pragma once

#include <array>
#include <cstdint>
#include <vector>

// CPU-only copper overlay values. No Chunk*, Logic_Manager*, GPU handle or
// reference to world-owned memory may cross the simulation/render boundary.
namespace Copper_Wire_Frame {
struct Wire {
    std::array<int, 3> cell{};
    std::uint8_t shape_meta = 0;
    int signal = 0; // Preserve the original append(int) range checks exactly.
};

template<class Candidates, class Read, class Meta, class IsWire, class Shape>
std::vector<Wire> capture(const Candidates& candidates, Read&& read, Meta&& meta,
                          IsWire&& is_wire, Shape&& shape) {
    std::vector<Wire> output;
    output.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        // Keep the original test-before-shape order. A wire may disappear
        // between a solver pass and the Post-tick visual capture.
        if (!is_wire(read(candidate.pos))) continue;
        const auto shape_meta = shape(meta(candidate.pos),candidate.pos,read,meta);
        output.push_back({{candidate.pos.x,candidate.pos.y,candidate.pos.z},
                          shape_meta,candidate.level});
    }
    return output;
}
} // namespace Copper_Wire_Frame
