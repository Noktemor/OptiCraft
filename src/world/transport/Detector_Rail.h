#pragma once
#include "world/transport/Powered_Rail.h"

namespace Detector_Rail {
inline constexpr bool detector(Block_Types t){
    return t==Block_Types::Detector_Rail||t==Block_Types::Detector_Rail_On;
}
// The low bits are track geometry; the high nibble holds the last cargo sample.
inline constexpr uint8_t with_cargo(uint8_t metadata,unsigned signal){
    return uint8_t((metadata&15u)|((signal&15u)<<4u));
}
inline constexpr unsigned cargo(Block_Types t,uint8_t metadata){
    return t==Block_Types::Detector_Rail_On?metadata>>4u:0u;
}
inline constexpr bool track(Block_Types t){return t==Block_Types::Mine_Rail||detector(t)||Powered_Rail::inductive(t);}
}
