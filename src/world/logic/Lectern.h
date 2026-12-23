#pragma once
#include "world/books/Player_Book.h"
#include <algorithm>
#include <cstdint>

namespace Lectern {
constexpr uint8_t pulse=64u;
constexpr uint8_t signal(uint8_t meta){return (meta>>2u)&15u;}
constexpr unsigned level(size_t page,size_t count){
    return count==0?0u:count==1?15u:1u+unsigned(14*std::min(page,count-1)/(count-1));
}
// The current book limit makes every page distinguishable by its level.
static_assert(Player_Book::max_pages<=15);
constexpr size_t page_for(uint8_t meta,size_t count){
    for(size_t i=0;i<count;++i)if(level(i,count)==signal(meta))return i;
    return 0;
}
constexpr uint8_t state(uint8_t facing,size_t page,size_t count,bool turning){
    return uint8_t((facing&3u)|(level(page,count)<<2u)|(turning&&count?pulse:0u));
}
}
