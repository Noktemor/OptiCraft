#pragma once
#include "world/blocks/Banner_Rules.h"
namespace Shield_Banner {
inline constexpr unsigned first=1357, count=Banner_Rules::colors*Banner_Rules::designs, last=first+count-1;
inline constexpr bool decorated(Block_Types t) noexcept {return unsigned(t)>=first&&unsigned(t)<=last;}
inline constexpr bool shield(Block_Types t) noexcept {return t==Block_Types::Banded_Shield||decorated(t);}
inline constexpr Block_Types from_banner(Block_Types banner) noexcept {
    return Banner_Rules::is_banner(banner)?Block_Types(first+unsigned(banner)-Banner_Rules::first):Block_Types::Air;
}
inline constexpr bool same_family(Block_Types a,Block_Types b) noexcept {return a==b||(shield(a)&&shield(b));}
}
