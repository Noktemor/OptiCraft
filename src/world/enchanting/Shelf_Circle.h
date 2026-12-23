#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>

namespace Shelf_Circle {
    inline constexpr int max_shelves=15;
    enum class Cell { Unavailable, Air, Shelf, Obstruction };

    struct Snapshot {
        std::uint32_t mask=0;
        [[nodiscard]] constexpr int active() const noexcept {
            return std::min(std::popcount(mask),max_shelves);
        }
        [[nodiscard]] constexpr int rank_bonus() const noexcept {return active()/5;}
        [[nodiscard]] constexpr int requirement_discount() const noexcept {return active()/3;}
        [[nodiscard]] constexpr bool operator==(const Snapshot&) const noexcept=default;
    };

    // Relative to the table. A missing cell is never Air. Treat the 8 inner
    // directions separately, then test the two outer rings without duplicates.
    template <typename Read_Cell>
    [[nodiscard]] constexpr Snapshot scan(Read_Cell&& read) {
        bool open[3][3]{};
        for(int z=-1;z<=1;++z) for(int x=-1;x<=1;++x) {
            if(x==0&&z==0)continue;
            open[x+1][z+1]=read(x,0,z)==Cell::Air&&read(x,1,z)==Cell::Air;
        }
        Snapshot result{};
        unsigned i=0;
        constexpr auto sign_index=[](int n){return (n>0)-(n<0)+1;};
        for(int z=-2;z<=2;++z) for(int x=-2;x<=2;++x) {
            if(x>-2&&x<2&&z>-2&&z<2)continue;
            const bool pass=open[sign_index(x)][sign_index(z)];
            for(int y=0;y<2;++y,++i)
                if(pass&&read(x,y,z)==Cell::Shelf)result.mask|=std::uint32_t{1}<<i;
        }
        return result;
    }
}
