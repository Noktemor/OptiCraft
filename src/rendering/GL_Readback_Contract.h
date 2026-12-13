#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

// No CPU metadata is published until the entire mapped range has been copied
// and unmapping has confirmed that its contents were valid.
namespace GL_Readback_Contract {
enum class Fence { Ready, Busy, Replace };
enum class Read { Valid, Retry, Rebuild };
constexpr Fence classify(bool signalled, bool timeout) noexcept {
    return signalled ? Fence::Ready : (timeout ? Fence::Busy : Fence::Replace);
}
inline constexpr unsigned max_map_attempts = 3;
constexpr bool matches(int current_handle, uint64_t current_version, uint64_t current_ticket,
                       int handle, uint64_t version, uint64_t ticket) noexcept {
    return ticket != 0 && current_handle == handle && current_version == version && current_ticket == ticket;
}
// Destination is preallocated BEFORE mapping; copying uint32_t cannot throw.
// A signalled fence is a prerequisite, including on the Rebuild path.
template<class Map, class Unmap>
Read read(std::span<uint32_t> staging, unsigned& failed_maps, Map&& map, Unmap&& unmap) {
    const uint32_t* source = map();
    if (!source) return ++failed_maps < max_map_attempts ? Read::Retry : Read::Rebuild;
    std::copy_n(source, staging.size(), staging.data());
    failed_maps = 0;
    return unmap() ? Read::Valid : Read::Rebuild;
}
}
