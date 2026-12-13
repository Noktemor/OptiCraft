#pragma once

#include "world/blocks/Block_Types.h"

namespace Copper_Button {
inline bool wooden(Block_Types t) {
    return t!=Block_Types::Button&&t!=Block_Types::Button_Pressed&&
           static_cast<unsigned>(t)!=408u&&get_block_props(t).shape==Block_Shape::Button;
}
}
