#pragma once
#include "world/blocks/Block_Types.h"

// Canonical catalogue IDs, not localized names or a substring such as "slab".
// Only stateless world blocks are listed: storage owners are never consumed.
namespace Fire_Materials {
constexpr bool flammable(Block_Types type) noexcept {
    const auto id=static_cast<unsigned>(type);
    if((id>=15&&id<=28)||(id>=56&&id<=58)||(id>=166&&id<=181)||
       (id>=201&&id<=208)||(id>=217&&id<=219)||(id>=221&&id<=223)||
       (id>=225&&id<=256))return true; // logs, planks, foliage, wooden half blocks
    // Sixteen wood sets start at 265, spacing eight: fence and gate only.
    if(id>=265&&id<=386&&((id-265)%8u)<2u)return true;
    if(id==124||(id>=128&&id<=133)||(id>=209&&id<=216)||id==220||id==224||id==261||id==262||(id>=463&&id<=476)||
       id==412||id==413||(id>=1140&&id<=1153)||id==1288||id==1319||id==1320)return true;
    // Thin natural vegetation. Aquatic plants and paired tall plants are
    // deliberately omitted: their water/pair owners own removal.
    if(id==9||id==10||id==29||id==30||id==31||id==45||id==194||id==195||
       id==197||id==198||id==199||id==200||(id>=440&&id<=445)||
       id==1089||id==1344)return true;
    return false;
}
}
