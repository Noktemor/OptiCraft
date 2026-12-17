#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Scratch optical properties shared by both CPU solvers.  Two bitplanes replace
// one byte/voxel; flags are immutable after the snapshot scan.
class Light_Optical_Mask {
    std::vector<uint64_t> loaded_, transparent_;
public:
    explicit Light_Optical_Mask(size_t cells)
        : loaded_((cells+63u)/64u), transparent_(loaded_.size()) {}
    void set(size_t i, bool transparent) noexcept {
        const auto bit=uint64_t{1}<<(i&63u);
        loaded_[i>>6u]|=bit;
        if(transparent)transparent_[i>>6u]|=bit;
    }
    [[nodiscard]] bool loaded(size_t i) const noexcept {
        return (loaded_[i>>6u]>>(i&63u))&1u;
    }
    [[nodiscard]] bool transparent(size_t i) const noexcept {
        return (transparent_[i>>6u]>>(i&63u))&1u;
    }
    // Extract up to 64 consecutive bits, including rows that start mid-word.
    // Padding is zero, never read beyond the last allocated word.
    [[nodiscard]] uint64_t transparent_word(size_t i,unsigned count) const noexcept {
        const size_t j=i>>6u;const unsigned shift=unsigned(i&63u);
        uint64_t bits=transparent_[j]>>shift;
        if(shift&&j+1<transparent_.size())bits|=transparent_[j+1]<<(64-shift);
        return count==64?bits:bits&((uint64_t{1}<<count)-1);
    }
    [[nodiscard]] size_t storage_bytes() const noexcept {
        return (loaded_.size()+transparent_.size())*sizeof(uint64_t);
    }
};
