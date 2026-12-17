#include "core/game/Hud_Item_Slot.h"

#include "entities/effects/Status_Effects.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/player/Inventory.h"
#include "entities/player/Thorn_Crown.h"
#include "mobs/Animal_Lead.h"
#include "physics/Web_Contact.h"
#include "utils/text/Localization.h"
#include "world/survey/Survey_Map.h"
#include "world/transport/Detector_Rail.h"
#include "world/transport/Powered_Rail.h"

// infinite_stack — Creative: там стак хранится как {блок, count = 0} («запас бесконечен», см.
// Inventory::get_hotbar_slot / get_panel_slot), и Item_Stack::is_empty() (count <= 0) принимал
// ВСЕ такие слоты за пустые — иконки блоков в инвентаре и хотбаре Creative просто не рисовались.
Hud_Inventory_Slot make_hud_slot(const Item_Stack& stack, bool infinite_stack) {
    const bool empty = stack.type == Block_Types::Air || (!infinite_stack && stack.count <= 0);
    if (empty) {
        return {glm::vec4(0.0f), "", 0, true};
    }
    const Block_Properties& props = get_block_props(stack.type);
    // Иконка — верхняя грань блока (для большинства блоков она же самая узнаваемая).
    // UV уже предрасчитан Block_Registry при загрузке blocks.json — атлас тут
    // спрашивать по индексу больше не нужно, просто читаем готовый прямоугольник.
    float durability = -1.0f;
    const int max_durability = effective_max_durability(stack);
    if (max_durability > 0 && stack.damage > 0) {
        durability = 1.0f - static_cast<float>(stack.damage) / static_cast<float>(max_durability);
    }
    std::string display_name=stack.custom_name.empty()
        ? (stack.type==Block_Types::Sun_Halo?tr("block.sun_halo"):
           stack.type==Block_Types::Moon_Amulet?tr("block.moon_amulet"):
           stack.type==Block_Types::Moon_Mantle?tr("block.moon_mantle"):
           stack.type==Thorn_Crown::item?tr("block.thorn_crown"):
           stack.type==Block_Types::Mob_Name_Tag?tr("item.name_tag"):
           stack.type==Block_Types::Golden_Apple?tr("item.golden_apple"):
           stack.type==Block_Types::Enchanted_Golden_Apple?tr("item.enchanted_golden_apple"):
           stack.type==Block_Types::Iron_Bucket?tr("item.iron_bucket"):
           stack.type==Block_Types::Milk_Bucket?tr("item.milk_bucket"):
           stack.type==Block_Types::Water_Bucket?tr("item.water_bucket"):
           stack.type==Block_Types::Lava_Bucket?tr("item.lava_bucket"):
           stack.type==Block_Types::Cake?tr("item.cake"):
           stack.type==Block_Types::Pumpkin_Seeds?tr("item.pumpkin_seeds"):
           stack.type==Block_Types::Melon_Seeds?tr("item.melon_seeds"):
           stack.type==Block_Types::Pumpkin?tr("item.pumpkin"):
           stack.type==Block_Types::Melon?tr("item.melon"):
           stack.type==Block_Types::Melon_Slice?tr("item.melon_slice"):
           stack.type==Block_Types::Carved_Pumpkin?tr("item.carved_pumpkin"):
           stack.type==Block_Types::Pumpkin_Lantern?tr("item.pumpkin_lantern"):
           stack.type==Block_Types::Rift_Mist_Flask?tr("item.rift_mist_flask"):
           is_lingering(stack.type)?tr("item.lingering."+std::to_string(unsigned(stack.type))):
           Arrow_Ammo::tipped(stack.type)?tr("item.tipped."+std::to_string(unsigned(stack.type))):
           stack.type==k_life_charm_item?tr("item.life_charm"):
           stack.type==Web_Contact::block?tr("block.mine_cobweb"):
           stack.type==Animal_Lead::item?tr("lead.item"):
           stack.type==Block_Types::Copper_Cell?tr("block.copper_cell"):
           Detector_Rail::detector(stack.type)?tr("block.detector_rail"):
           Powered_Rail::is(stack.type)?tr("block.powered_rail"):
           stack.type==k_blank_survey_map?tr("survey.empty"):
           stack.type==k_filled_survey_map?tr("survey.title")+" #"+std::to_string(stack.survey_id):props.name) : stack.custom_name;
    const int enchant_count=stack.enchant_durability+stack.enchant_efficiency+stack.enchant_fortune+
        stack.enchant_sharpness+stack.enchant_protection+stack.enchant_looting+stack.enchant_feather_falling;
    if (enchant_count>0) {
        display_name += " [";
        if (stack.enchant_durability) display_name += " U"+std::to_string(stack.enchant_durability);
        if (stack.enchant_efficiency) display_name += " E"+std::to_string(stack.enchant_efficiency);
        if (stack.enchant_fortune) display_name += " F"+std::to_string(stack.enchant_fortune);
        if (stack.enchant_sharpness) display_name += " S"+std::to_string(stack.enchant_sharpness);
        if (stack.enchant_protection) display_name += " P"+std::to_string(stack.enchant_protection);
        if (stack.enchant_looting) display_name += " L"+std::to_string(stack.enchant_looting);
        if (stack.enchant_feather_falling) display_name += " FF"+std::to_string(stack.enchant_feather_falling);
        display_name += " ]";
    }
    Hud_Inventory_Slot slot{props.uv_icon, display_name, stack.count, false, durability};
    slot.enchanted = enchant_count > 0;
    // В превью повторяем не только материал, но и базовую форму блока.
    // Иначе shaped-блоки (например, ступеньки) ошибочно выглядели обычными кубами.
    if (!props.is_item && props.mesh_style == Block_Mesh_Style::Block) {
        slot.as_stairs = props.shape == Block_Shape::Stairs;
        slot.as_slab = props.shape == Block_Shape::Slab;
        slot.as_cube = props.shape == Block_Shape::None;
        // Instead of displaying their upper texture as a flat sprite, draw their real silhouette.
        switch (props.shape) {
            case Block_Shape::PressurePlate:
            case Block_Shape::Button:
                slot.icon_shape=props.shape;
                break;
            case Block_Shape::Bed:
            case Block_Shape::Door:
            case Block_Shape::Trapdoor:
                break; // separate illustration stored in texture.icon
            case Block_Shape::CopperTorchPost:
                slot.icon_shape=Block_Shape::TorchPost; // neutral upright inventory pose
                break;
            case Block_Shape::TorchPost:
            case Block_Shape::LeverPost:
                slot.icon_shape = props.shape;
                break;
            default: break;
        }
        slot.uv_cube_top = props.textures.top;
        slot.uv_cube_left = props.textures.has_front ? props.textures.front : props.textures.side;
        slot.uv_cube_right = props.textures.side;
        slot.uv_cube_bottom = props.textures.bottom;
    }
    return slot;
}
