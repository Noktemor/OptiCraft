#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include "world/blocks/Chainmail_Armor.h"

// Original 16px voxel armor material tiles. Immutable and shared by both
// renderers; the texture is generated at resource creation, never per mob.
namespace Mob_Armor_Texture {
inline int material_index(Block_Types type,uint32_t color=0) noexcept {
    if(leather_armor(type)&&color)return 6;
    if(Chainmail_Armor::is(type))return 5;
    switch(type){
        case Block_Types::Leather_Helmet: case Block_Types::Leather_Chestplate: case Block_Types::Leather_Leggings: case Block_Types::Leather_Boots: return 0;
        case Block_Types::Gold_Helmet: case Block_Types::Gold_Chestplate: case Block_Types::Gold_Leggings: case Block_Types::Gold_Boots: return 1;
        case Block_Types::Iron_Helmet: case Block_Types::Iron_Chestplate: case Block_Types::Iron_Leggings: case Block_Types::Iron_Boots: return 2;
        case Block_Types::Diamond_Helmet: case Block_Types::Diamond_Chestplate: case Block_Types::Diamond_Leggings: case Block_Types::Diamond_Boots: return 3;
        default: return 4;
    }
}
inline glm::vec3 tint(Block_Types type,uint32_t color) noexcept {
    if(!leather_armor(type)||!color)return glm::vec3(1.f);
    return {(16.f+float((color>>16)&255u))/271.f,(16.f+float((color>>8)&255u))/271.f,(16.f+float(color&255u))/271.f};
}
inline constexpr std::array<std::array<uint8_t,3>,5> palette{{
    {120,78,54},{232,195,56},{187,191,198},{92,219,217},{126,126,126}}};
inline std::array<uint8_t,4> pixel(unsigned material,int x,int y) noexcept {
    if(material==5)return Chainmail_Armor::weave(x,y);
    if(material==6){
        const auto leather=pixel(0,x,y);
        const uint8_t shade=uint8_t(std::min(255u,(unsigned(leather[0])*255u+85u)/170u));
        return {shade,shade,shade,255};
    }
    material=std::min(material,4u);const auto& color=palette[material];
    // Broad stamped plate facets, small deliberate wear pixels, rim bevel.
    const unsigned hash=(unsigned(x/2)*37u+unsigned(y/2)*73u+material*19u) ^
                        (unsigned(x/2)*unsigned(y/2)*11u);
    int delta=int(hash%9)-4;
    if(material==0) {
        delta=delta*3;
        if(x==0||x==15||y==0||y==15)delta-=14;
        if((y==1||y==14)&&x%3==1)delta+=38; // warm leather stitching
    }else{
        delta*=2;
        if(y==0||x==0)delta+=26;
        else if(y==15||x==15)delta-=42;
        else if(y==1||x==1)delta+=13;
        else if((x+y==8||x+y==9)&&x>=2&&x<=6)delta+=16;
        else if((x==12&&y==11)||(x==4&&y==12))delta-=13;
    }
    return {uint8_t(std::clamp(int(color[0])+delta,0,255)),
            uint8_t(std::clamp(int(color[1])+delta,0,255)),
            uint8_t(std::clamp(int(color[2])+delta,0,255)),255};
}
inline std::array<uint8_t,16*16*4> tile(unsigned material) noexcept {
    std::array<uint8_t,16*16*4> result{};
    for(int y=0;y<16;++y)for(int x=0;x<16;++x){
        const auto p=pixel(material,x,y);
        std::copy(p.begin(),p.end(),result.begin()+(y*16+x)*4);
    }
    return result;
}
}
