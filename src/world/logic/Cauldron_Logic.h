#pragma once
#include "world/blocks/Block_Types.h"
#include <optional>

namespace Cauldron_Logic {
using B=Block_Types;
inline constexpr B block=static_cast<B>(418);
inline constexpr uint8_t empty=0,water_full=3,lava_full=4;
constexpr int analog(uint8_t m) noexcept {
    if(m<=water_full)return m;
    if(m==lava_full)return 3;
    // 5–7 зарезервированы под уровни рыхлого снега.
    return m<=7?m-4:0;
}
struct Edit { uint8_t level;B result; };
constexpr std::optional<Edit> bucket(B held,uint8_t meta) noexcept {
    if(held==B::Water_Bucket&&meta!=water_full)return Edit{water_full,B::Iron_Bucket};
    if(held==B::Lava_Bucket&&meta!=lava_full)return Edit{lava_full,B::Iron_Bucket};
    if(held==B::Iron_Bucket&&meta==water_full)return Edit{empty,B::Water_Bucket};
    if(held==B::Iron_Bucket&&meta==lava_full)return Edit{empty,B::Lava_Bucket};
    return {};
}
constexpr std::optional<Edit> flask(B held,uint8_t meta) noexcept {
    if(held==B::Empty_Flask&&meta>0&&meta<=water_full)
        return Edit{uint8_t(meta-1),B::Water_Flask};
    if(held==B::Water_Flask&&meta<water_full)
        return Edit{uint8_t(meta+1),B::Empty_Flask};
    return {};
}
}
