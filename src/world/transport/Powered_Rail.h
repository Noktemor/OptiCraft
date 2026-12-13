#pragma once
#include "world/blocks/Block_Types.h"

namespace Activator_Rail {
inline constexpr bool is(Block_Types t){return t==Block_Types::Activator_Rail||t==Block_Types::Activator_Rail_On;}
}

namespace Powered_Rail {
inline constexpr bool is(Block_Types t){return t==Block_Types::Powered_Rail||t==Block_Types::Powered_Rail_On;}
inline constexpr bool inductive(Block_Types t){return is(t)||Activator_Rail::is(t);}
inline constexpr Block_Types with_power(Block_Types t,bool on){
    if(Activator_Rail::is(t))return on?Block_Types::Activator_Rail_On:Block_Types::Activator_Rail;
    return on?Block_Types::Powered_Rail_On:Block_Types::Powered_Rail;
}
inline constexpr unsigned max_hops=8;
inline constexpr unsigned axis(uint8_t tag){return tag&1u;} // 0 N/S, 1 E/W
struct No_Metadata {constexpr uint8_t operator()(glm::ivec3)const{return 255u;}};
template<class Meta>
bool accepts(Block_Types t,glm::ivec3 p,unsigned heading,const Meta& meta){
    if(!inductive(t))return true;
    const auto m=meta(p);
    return m==255u||axis(m)==(heading&1u);
}
}
