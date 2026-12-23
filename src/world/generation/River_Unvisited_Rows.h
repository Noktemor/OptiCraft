#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// One bit per undiscovered regional flood node. The outer rows and the
// one-bit x apron are zero, so every boundary query uses the same operations.
// Mask bit order is NW,N,NE,W,E,SW,S,SE: a caller can consume ascending bits
// without changing the priority flood's deterministic discovery/tie policy.
template<int Side>
class River_Unvisited_Rows {
    static_assert(Side>0);
    static constexpr size_t Words=(Side+2+63)/64;
    std::array<std::array<uint64_t,Words>,Side+2> rows_{};
public:
    River_Unvisited_Rows() noexcept {
        std::array<uint64_t,Words> interior{};
        for(int x=0;x<Side;++x)interior[size_t(x+1)>>6]|=uint64_t{1}<<((x+1)&63);
        for(int z=1;z<=Side;++z)rows_[z]=interior;
    }
    void discover(int x,int z) noexcept {
        rows_[z+1][size_t(x+1)>>6]&=~(uint64_t{1}<<((x+1)&63));
    }
    // Seed words are indexed without the apron; translate once per word.
    void discover_word(int z,size_t word,uint64_t seeds) noexcept {
        rows_[z+1][word]&=~(seeds<<1);
        if(word+1<Words)rows_[z+1][word+1]&=~(seeds>>63);
    }
    uint8_t neighbours(int x,int z) const noexcept {
        const size_t word=size_t(x)>>6;
        const unsigned shift=unsigned(x)&63u;
        const auto three=[&](int row){
            uint64_t v=rows_[row][word]>>shift;
            if(shift>61u)v|=rows_[row][word+1]<<(64u-shift);
            return uint8_t(v&7u);
        };
        const unsigned a=three(z),b=three(z+1),c=three(z+2);
        return uint8_t(a|((b&1u)<<3u)|((b&4u)<<2u)|(c<<5u));
    }
};
