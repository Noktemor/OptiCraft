#pragma once
#include <cstdint>
#include <cstddef>
namespace Chunk_Residency {
// Non-authoritative visual evidence for an immutable CRC-checked record.
// Not a collision or edit proof. A changed physical/payload identity
// withdraws the saved image even if the replacement is optically equivalent.
struct Visual_Record {
    int x=0,y=0,z=0;
    uint32_t sector=0,bytes=0,format=0,checksum=0;
    bool operator==(const Visual_Record&)const=default;
};
// Oversize frames have no bounded proof; avoid shifts by 64.
inline constexpr uint64_t visual_record_mask(size_t n) noexcept {
    return n>=64 ? UINT64_MAX : (uint64_t{1}<<n)-1;
}
enum class Visual_Validation:uint8_t { Busy, Changed, Match };
}
