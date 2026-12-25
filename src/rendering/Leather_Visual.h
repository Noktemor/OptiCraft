#pragma once
#include "world/blocks/Block_Types.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Item_Tint_Range.h"
#include <optional>
namespace Leather_Visual {
inline bool leather(Block_Types type) noexcept{
    return unsigned(type)>=unsigned(Block_Types::Leather_Helmet)&&unsigned(type)<=unsigned(Block_Types::Leather_Boots);
}
inline std::optional<glm::vec4> icon(Block_Types type,uint32_t p,const char* surface=nullptr){
    if(!leather(type)||!Item_Tint::explicit_rgb(p))return {};
    static constexpr const char* names[]={"oc_leather_neutral_helmet","oc_leather_neutral_chestplate","oc_leather_neutral_leggings","oc_leather_neutral_boots"};
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    const auto* key=surface?surface:names[unsigned(type)-unsigned(Block_Types::Leather_Helmet)];
    if(!atlas||!atlas->has_sprite(key))return {};
    return atlas->get_uv_coords(key);
}
}
