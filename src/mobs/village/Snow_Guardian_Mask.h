#pragma once
#include <optional>
#include <utility>

namespace Snow_Guardian_Mask {
// VILLAGE_1 optional construction suffix. Old rows 0/1/2 remain identical.
struct Construction { bool player_built=false,snow=false,unmasked=false; };
constexpr std::optional<Construction> decode(unsigned code) noexcept {
    switch(code){
        case 0:return Construction{};
        case 1:return Construction{true,false,false};
        case 2:return Construction{true,true,false};
        case 3:return Construction{true,true,true};
        default:return {};
    }
}
constexpr unsigned encode(Construction c) noexcept {
    return !c.player_built?0u:!c.snow?1u:c.unmasked?3u:2u;
}
// Preparation owns all fallible work (asset and reserved drop). Only publish
// after the one-way state change, on the same simulation owner.
template<class Prepare,class Publish>
bool remove(bool snow,bool& unmasked,Prepare&& prepare,Publish&& publish) {
    if(!snow||unmasked||!std::forward<Prepare>(prepare)())return false;
    unmasked=true;
    std::forward<Publish>(publish)();
    return true;
}
}
