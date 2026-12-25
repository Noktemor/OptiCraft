#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace Recipe_Discovery {
// 36 inventory slots, offhand, four armor slots, four local crafting
// cells, and one carried stack. Only committed physical stacks are sampled.
inline constexpr std::size_t max_types=46;
struct Entry {
    Block_Types item=Block_Types::Air;
    uint8_t count=0;
    bool operator==(const Entry&) const=default;
};
struct Stock {
    std::array<Entry,max_types> entries{};
    std::size_t size=0;
    bool operator==(const Stock&) const=default;
    void add(Block_Types item,int count) noexcept {
        if(item==Block_Types::Air||count<=0)return;
        const auto first=entries.begin(),last=first+size;
        const auto at=std::lower_bound(first,last,item,[](const Entry& e,Block_Types id){return e.item<id;});
        if(at!=last&&at->item==item){at->count=uint8_t(std::min(9,int(at->count)+std::min(9,count)));return;}
        if(size==max_types)return;
        std::move_backward(at,last,last+1);
        *at={item,uint8_t(std::min(9,count))};++size;
    }
};
}
