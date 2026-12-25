#pragma once
#include "world/fluids/Waterlogged.h"
#include <optional>

namespace Liquid_Bucket {
using B=Block_Types;
constexpr bool liquid(B type) noexcept {return type==B::Water||type==B::Lava;}
constexpr bool source(B type,uint8_t meta) noexcept {
    return liquid(type)&&(meta&(Block_Meta::fluid_level_mask|Block_Meta::fluid_falling_bit))==0;
}
constexpr B contents(B item) noexcept {
    return item==B::Water_Bucket?B::Water:item==B::Lava_Bucket?B::Lava:B::Air;
}
constexpr B full(B liquid_type) noexcept {
    return liquid_type==B::Water?B::Water_Bucket:liquid_type==B::Lava?B::Lava_Bucket:B::Air;
}
struct Plan {B result;B cell;bool steam=false;uint8_t meta=0;};
constexpr std::optional<Plan> collect(B type,uint8_t meta,Block_Shape shape=Block_Shape::None) noexcept {
    if(type==Lily_Pad::block)return {}; // collect the leaf before scooping its source
    if(Waterlogged::aquatic(type))
        return source(B::Water,meta)?std::optional<Plan>{Plan{B::Water_Bucket,B::Air}}:std::nullopt;
    if(Waterlogged::wet(shape,meta))return Plan{B::Water_Bucket,type,false,Waterlogged::drain(meta)};
    if(!source(type,meta))return {};
    return Plan{full(type),B::Air};
}
constexpr std::optional<Plan> pour(B item,B target,uint8_t meta,bool nether,Block_Shape shape=Block_Shape::None) noexcept {
    const auto type=contents(item);
    if(!liquid(type))return {};
    if(type==B::Water&&Waterlogged::aquatic(target)){
        if(source(B::Water,meta))return {};
        return Plan{B::Iron_Bucket,target,nether,nether?meta:uint8_t{0}};
    }
    if(type==B::Water&&Waterlogged::supports(shape)){
        if(Waterlogged::wet(shape,meta))return {};
        return Plan{B::Iron_Bucket,target,nether,nether?meta:Waterlogged::fill(meta)};
    }
    // Do not overwrite a container, other liquid or any full source.
    if(target!=B::Air&&(target!=type||source(target,meta)))return {};
    if(nether&&type==B::Water)return Plan{B::Iron_Bucket,target,true};
    return Plan{B::Iron_Bucket,type};
}
constexpr std::optional<Plan> dispenser(B item,B target,uint8_t meta,bool nether,Block_Shape shape=Block_Shape::None) noexcept {
    if(item==B::Iron_Bucket)return collect(target,meta,shape);
    // Раздатчик возвращает пустое ведро даже при выливании в такой же источник.
    if(const auto fluid=contents(item);liquid(fluid)&&fluid==target&&source(target,meta))
        return Plan{B::Iron_Bucket,target,nether&&fluid==B::Water};
    return pour(item,target,meta,nether,shape);
}
}
