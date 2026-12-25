#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
namespace Glass_Panes {
using B=Block_Types;
inline constexpr B glass=B(260),clear_pane=B(410);
inline constexpr unsigned glass_first=784, pane_first=1301, colors=16;
inline constexpr bool colored_glass(B b) noexcept{return unsigned(b)>=glass_first&&unsigned(b)<glass_first+colors;}
inline constexpr bool colored_pane(B b) noexcept{return unsigned(b)>=pane_first&&unsigned(b)<pane_first+colors;}
inline constexpr bool full_glass(B b) noexcept{return b==glass||colored_glass(b);}
inline constexpr bool pane(B b) noexcept{return b==clear_pane||colored_pane(b);}
inline constexpr bool fragile(B b) noexcept{return b==glass||colored_glass(b)||pane(b);}
inline constexpr B glass_for(unsigned color) noexcept{return B(glass_first+color);}
inline constexpr B pane_for(unsigned color) noexcept{return B(pane_first+color);}
inline constexpr std::array<const char*,colors> names{
    "block.pane.white","block.pane.orange","block.pane.magenta","block.pane.light_blue",
    "block.pane.yellow","block.pane.lime","block.pane.pink","block.pane.gray",
    "block.pane.light_gray","block.pane.cyan","block.pane.purple","block.pane.blue",
    "block.pane.brown","block.pane.green","block.pane.red","block.pane.black"};
}
