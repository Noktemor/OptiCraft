#include "world/enchanting/Bow_Force.h"
#include "world/enchanting/Water_Call.h"
#include "world/enchanting/Enchanting.h"
#include "core/game/Hud_Item_Slot.h"
#include <algorithm>

#include "entities/effects/Status_Effects.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/player/Inventory.h"
#include "entities/player/Thorn_Crown.h"
#include "mobs/Animal_Lead.h"
#include "mobs/village/Village_Rules.h"
#include "physics/Web_Contact.h"
#include "utils/text/Localization.h"
#include "world/blocks/Wool_Carpet.h"
#include "world/blocks/Sandstone_Set.h"
#include "world/blocks/Stone_Masonry.h"
#include "world/fishing/Fish_Food.h"
#include "world/survey/Survey_Map.h"
#include "core/game/Familiar_Item_Names.h"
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
    const int carpet=Wool_Carpet::palette_index(stack.type);
    const char* fish=Fish_Food::label(stack.type);
    const char* sandstone=Sandstone_Set::label(stack.type);
    const char* masonry=Stone_Masonry::label(stack.type);
    const char* familiar=Familiar_Item_Names::key(stack.type);
    std::string display_name=stack.custom_name.empty()
        ? (stack.type==Block_Types::Wall_Art?tr("item.wall_art"):
           Block_ID(stack.type)==Village::survey_desk_id?tr("block.survey_desk"):
           masonry?tr(masonry):sandstone?tr(sandstone):fish?tr(fish):carpet>=0?tr(Wool_Carpet::labels[carpet]):
           stack.type==Block_Types::Sun_Halo?tr("block.sun_halo"):
           stack.type==Block_Types::Moon_Amulet?tr("block.moon_amulet"):
           stack.type==Block_Types::Moon_Mantle?tr("block.moon_mantle"):
           stack.type==Thorn_Crown::item?tr("block.thorn_crown"):
           stack.type==Block_Types::Knight_Challenge_Seal?tr("block.challenge_seal"):
           stack.type==Block_Types::Rift_Watch_Sigil?tr("block.rift_watch_sigil"):
           stack.type==Block_Types::Rift_Watch_Core?tr("block.rift_watch_core"):
           stack.type==Block_Types::Mob_Name_Tag?tr("item.name_tag"):
           stack.type==Block_Types::Golden_Apple?tr("item.golden_apple"):
           stack.type==Block_Types::Enchanted_Golden_Apple?tr("item.enchanted_golden_apple"):
           stack.type==Block_Types::Iron_Bucket?tr("item.iron_bucket"):
           stack.type==Block_Types::Milk_Bucket?tr("item.milk_bucket"):
           stack.type==Block_Types::Water_Bucket?tr("item.water_bucket"):
           stack.type==Block_Types::Lava_Bucket?tr("item.lava_bucket"):
           stack.type==Block_Types::Raw_Mutton?tr("item.raw_mutton"):
           stack.type==Block_Types::Cooked_Mutton?tr("item.cooked_mutton"):
           stack.type==Block_Types::Solar_Clock?tr("item.solar_clock"):
           stack.type==Block_Types::Wayfarer_Compass?tr("item.wayfarer_compass"):
           stack.type==Block_Types::Cake?tr("item.cake"):
           stack.type==Block_Types::Pumpkin_Seeds?tr("item.pumpkin_seeds"):
           stack.type==Block_Types::Melon_Seeds?tr("item.melon_seeds"):
           stack.type==Block_Types::Pumpkin?tr("item.pumpkin"):
           stack.type==Block_Types::Melon?tr("item.melon"):
           stack.type==Block_Types::Melon_Slice?tr("item.melon_slice"):
           stack.type==Block_Types::Glistering_Melon?tr("block.glistering_melon_slice"):
           stack.type==Block_Types::Prismarine_Shard?tr("item.prismarine_shard"):
           stack.type==Block_Types::Prismarine_Crystals?tr("item.prismarine_crystals"):
           stack.type==Block_Types::Prismarine?tr("block.prismarine"):
           stack.type==Block_Types::Prismarine_Bricks?tr("block.prismarine_bricks"):
           stack.type==Block_Types::Dark_Prismarine?tr("block.dark_prismarine"):
           stack.type==Block_Types::Sea_Lantern?tr("block.sea_lantern"):
           stack.type==Block_Types::Eye_Of_Ender?tr("item.rift_lens"):
           stack.type==Block_Types::End_Stone_Bricks?tr("block.end_stone_bricks"):
           stack.type==Block_Types::Chorus_Fruit?tr("item.chorus_fruit"):
           stack.type==Block_Types::Popped_Chorus_Fruit?tr("item.popped_chorus"):
           (stack.type==Block_Types::Purpur_Block||stack.type==Block_Types::Legacy_Purpur_Perch)?tr("block.purpur_block"):
           stack.type==Block_Types::Purpur_Pillar?tr("block.purpur_pillar"):
           stack.type==Block_Types::Purpur_Slab?tr("block.purpur_slab"):
           stack.type==Block_Types::Purpur_Stairs?tr("block.purpur_stairs"):
           stack.type==Block_Types::Chorus_Plant?tr("block.chorus_plant"):
           stack.type==Block_Types::Glowstone?tr("block.glowstone"):
           stack.type==Block_Types::Glowstone_Dust?tr("item.glowstone_dust"):
           stack.type==Block_Types::Nether_Quartz?tr("block.nether_quartz_ore"):
           stack.type==Block_Types::Quartz_Crystal?tr("block.quartz_crystal"):
           stack.type==Block_Types::Quartz_Block?tr("block.quartz_block"):
           stack.type==Block_Types::Chiseled_Quartz?tr("block.chiseled_quartz"):
           stack.type==Block_Types::Quartz_Pillar?tr("block.quartz_pillar"):
           stack.type==Block_Types::Quartz_Slab?tr("block.quartz_slab"):
           stack.type==Block_Types::Quartz_Stairs?tr("block.quartz_stairs"):
           stack.type==Block_Types::Nether_Brick_Slab?tr("block.nether_brick_slab"):
           stack.type==Block_Types::Nether_Brick_Stairs?tr("block.nether_brick_stairs"):
           stack.type==Block_Types::Nether_Brick_Fence?tr("block.nether_brick_fence"):
           stack.type==Block_Types::Nether_Wart?tr("block.nether_wart"):
           stack.type==Block_Types::Soul_Sand?tr("block.soul_sand"):
           stack.type==Block_Types::Nether_Wart_Block?tr("block.nether_wart_block"):
           stack.type==Block_Types::Nether_Brick?tr("block.nether_brick"):
           stack.type==Block_Types::Nether_Bricks?tr("block.nether_bricks"):
           stack.type==Block_Types::Red_Nether_Bricks?tr("block.red_nether_bricks"):
           stack.type==Block_Types::Healing_Draught?tr("block.healing_draught"):
           stack.type==Block_Types::Healing_Draught_II?tr("block.healing_draught_ii"):
           stack.type==Block_Types::Healing_Splash?tr("block.splash_healing_potion"):
           stack.type==Block_Types::Healing_Splash_II?tr("block.splash_healing_potion_ii"):
           stack.type==Block_Types::Rotten_Flesh?tr("item.rotten_flesh"):
           stack.type==Block_Types::Spider_Eye?tr("item.spider_eye"):
           stack.type==Block_Types::Fermented_Spider_Eye?tr("item.fermented_spider_eye"):
           stack.type==Block_Types::Harming_Draught?tr("item.harming_draught"):
           stack.type==Block_Types::Harming_Draught_II?tr("item.harming_draught_ii"):
           stack.type==Block_Types::Harming_Splash?tr("item.harming_splash"):
           stack.type==Block_Types::Harming_Splash_II?tr("item.harming_splash_ii"):
           stack.type==Block_Types::Weakness_Draught?tr("item.weakness_draught"):
           stack.type==Block_Types::Weakness_Splash?tr("item.weakness_splash"):
           (stack.type==Block_Types::Weakness_Draught_Extended||stack.type==Block_Types::Weakness_Splash_Extended)?
               tr("item.weakness."+std::to_string(unsigned(stack.type))):
           stack.type==Block_Types::Pack_Donkey_Spawn_Egg?tr("item.pack_donkey_spawn_egg"):
           stack.type==Block_Types::Anchor_Vault?tr("item.anchor_vault"):
           stack.type==Block_Types::Chipped_Anvil?tr("item.anvil.chipped"):
           stack.type==Block_Types::Damaged_Anvil?tr("item.anvil.damaged"):
           stack.type==Horse_Barding::iron?tr("item.horse_barding.iron"):
           stack.type==Horse_Barding::gilded?tr("item.horse_barding.gilded"):
           stack.type==Horse_Barding::diamond?tr("item.horse_barding.diamond"):
           stack.type==Block_Types::Carved_Pumpkin?tr("item.carved_pumpkin"):
           stack.type==Block_Types::Pumpkin_Lantern?tr("item.pumpkin_lantern"):
           stack.type==Block_Types::Updraft_Draught?tr("item.updraft_draught"):
           stack.type==Block_Types::Rift_Mist_Flask?tr("item.rift_mist_flask"):
           is_lingering(stack.type)?tr("item.lingering."+std::to_string(unsigned(stack.type))):
           stack.type==Block_Types::Beacon_Arrow?tr("item.beacon_arrow"):
           Arrow_Ammo::tipped(stack.type)?tr("item.tipped."+std::to_string(unsigned(stack.type))):
           stack.type==k_life_charm_item?tr("item.life_charm"):
           stack.type==Web_Contact::block?tr("block.mine_cobweb"):
           stack.type==Animal_Lead::item?tr("lead.item"):
           stack.type==Block_Types::Lightning_Rod?tr("block.lightning_rod"):
           stack.type==Block_Types::Bell?tr("block.copper_bell"):
           stack.type==Block_Types::Lectern?tr("block.copper_lectern"):
           stack.type==Block_Types::Scribe_Shelf?tr("block.scribe_shelf"):
           stack.type==Block_Types::Copper_Cell?tr("block.copper_cell"):
           Detector_Rail::detector(stack.type)?tr("block.detector_rail"):
           Powered_Rail::is(stack.type)?tr("block.powered_rail"):
           familiar?(tr(familiar)+(stack.type==k_filled_survey_map?" #"+std::to_string(stack.survey_id):"")):props.name) : stack.custom_name;
    if(stack.type==k_draft_book)display_name=tr("book.draft");
    if(stack.type==k_signed_book)display_name=stack.book?std::string(Player_Book::title(*stack.book)):tr("book.signed");
    if(stack.type==Block_Types::Soot_Ink)display_name=tr("book.ink");
    if(stack.custom_name.empty()&&stack.type>=Block_Types::Might_Draught&&stack.type<=Block_Types::Might_Splash_Extended)
        display_name=tr("item.might."+std::to_string(unsigned(stack.type)));
    const auto enchant_count=Enchanting::hud_rank_total(stack);
    if(enchant_count>0){
        display_name+=" [";
        for(const auto kind:Enchanting::hud_order){
            const auto& d=*Enchanting::definition(kind);
            const int rank=Enchanting::read_rank(stack,d);
            if(!rank)continue;
            const auto caption=Enchanting::rank_caption(d.hud_number,rank);
            display_name+=' ';
            if(!d.hud_short.empty()){
                display_name+=d.hud_short;
                display_name+=caption;
            }else{
                display_name+=d.key.empty()?std::string(d.name):tr(std::string(d.key));
                if(!caption.empty()){display_name+=' ';display_name+=caption;}
            }
        }
        display_name+=" ]";
    }
    if(Enchanting::level(stack,Enchanting::Kind::Stone_Oath)==1)
        display_name+=' '+tr("enchant.stone_oath.warning");
    if(Enchanting::level(stack,Enchanting::Kind::Fading_Trace)==1){
        const char* warning=stack.type==Block_Types::Enchanted_Book
            ? "enchant.fading_trace.book_warning" : "enchant.fading_trace.warning";
        display_name=tr(warning)+' '+display_name;
    }
    Hud_Inventory_Slot slot{props.uv_icon, display_name, stack.count, false, durability};
    slot.enchanted = enchant_count > 0;
    slot.wayfarer_compass = stack.type == Block_Types::Wayfarer_Compass;
    slot.solar_clock = stack.type == Block_Types::Solar_Clock;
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
