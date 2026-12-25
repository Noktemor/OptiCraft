#pragma once
#include "world/blocks/Block_Entity.h"
#include <functional>
#include <algorithm>
namespace Furnace_Experience {
// At most 64 visible spheres for a very large stored reward, without
// changing the actual experience, normal small batches or item persistence.
inline int denomination(int amount) noexcept {
    return std::max(7,amount/64+int(amount%64!=0));
}
template<class Prepare>
int claim(Block_Entity& e,Prepare&& prepare){
    if(e.type!=Block_Entity_Type::Furnace)return 0;
    const int amount=static_cast<int>(e.furnace_xp_hundredths/100u);
    if(!amount)return 0;
    std::function<void()> publish;
    if(!prepare(amount,publish)||!publish)return 0;
    publish(); // owner admitted all spheres before this no-allocation publication
    e.furnace_xp_hundredths-=static_cast<uint32_t>(amount)*100u;
    return amount;
}
}
