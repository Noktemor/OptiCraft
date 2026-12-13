#pragma once
#include <algorithm>
#include <cstddef>

// One greedy dispatch uses 576 workgroups per chunk. All other mesher
// dispatches use fewer. Header and readback allocations have fixed capacities.
namespace GL_Submission_Limits {
inline constexpr std::size_t greedy_groups_per_chunk = 576;
constexpr std::size_t batch_capacity(std::size_t storage_chunks, std::size_t groups_x) noexcept {
    return std::min(storage_chunks, groups_x / greedy_groups_per_chunk);
}
constexpr std::size_t remaining_budget(std::size_t budget, std::size_t used) noexcept {
    return used < budget ? budget - used : 0;
}
constexpr bool can_submit(std::size_t in_flight, std::size_t limit, std::size_t ring) noexcept {
    return in_flight < std::min(limit, ring);
}
constexpr bool wait_made_progress(std::size_t before, std::size_t after) noexcept {
    return after < before;
}
}
