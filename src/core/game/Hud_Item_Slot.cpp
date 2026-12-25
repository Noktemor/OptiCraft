#include "mobs/Fauna_Egg_Items.h"
#include "world/enchanting/Bow_Force.h"
#include "world/enchanting/Water_Call.h"
#include "world/enchanting/Enchanting.h"
#include "core/game/Hud_Item_Slot.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <algorithm>
#include <array>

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

namespace {
struct Fixed_Name_Row { Block_Types type; const char* key; unsigned phase; };
struct Fixed_Name { const char* key = nullptr; unsigned phase = 0; };

// The phases preserve precedence of the old static names around dynamic
// potion/arrow names. Resolve a localization key before constructing strings;
// this avoids compiling a deep cascade of std::string temporaries.
constexpr Fixed_Name_Row fixed_name_rows[] = {
    {Water_Splash::item, "item.splash_water_flask", 0},
    {Block_Types::Sun_Halo, "block.sun_halo", 0},
    {Block_Types::Moon_Amulet, "block.moon_amulet", 0},
    {Block_Types::Moon_Mantle, "block.moon_mantle", 0},
    {Thorn_Crown::item, "block.thorn_crown", 0},
    {Block_Types::Knight_Challenge_Seal, "block.challenge_seal", 0},
    {Block_Types::Rift_Watch_Sigil, "block.rift_watch_sigil", 0},
    {Block_Types::Rift_Watch_Core, "block.rift_watch_core", 0},
    {Block_Types::Mob_Name_Tag, "item.name_tag", 0},
    {Block_Types::Golden_Apple, "item.golden_apple", 0},
    {Block_Types::Enchanted_Golden_Apple, "item.enchanted_golden_apple", 0},
    {Block_Types::Iron_Bucket, "item.iron_bucket", 0},
    {Block_Types::Milk_Bucket, "item.milk_bucket", 0},
    {Block_Types::Water_Bucket, "item.water_bucket", 0},
    {Block_Types::Lava_Bucket, "item.lava_bucket", 0},
    {Block_Types::Raw_Mutton, "item.raw_mutton", 0},
    {Block_Types::Cooked_Mutton, "item.cooked_mutton", 0},
    {Block_Types::Solar_Clock, "item.solar_clock", 0},
    {Block_Types::Wayfarer_Compass, "item.wayfarer_compass", 0},
    {Block_Types::Cake, "item.cake", 0},
    {Block_Types::Pumpkin_Seeds, "item.pumpkin_seeds", 0},
    {Block_Types::Melon_Seeds, "item.melon_seeds", 0},
    {Block_Types::Pumpkin, "item.pumpkin", 0},
    {Block_Types::Melon, "item.melon", 0},
    {Block_Types::Melon_Slice, "item.melon_slice", 0},
    {Block_Types::Glistering_Melon, "block.glistering_melon_slice", 0},
    {Block_Types::Prismarine_Shard, "item.prismarine_shard", 0},
    {Block_Types::Prismarine_Crystals, "item.prismarine_crystals", 0},
    {Block_Types::Prismarine, "block.prismarine", 0},
    {Block_Types::Prismarine_Bricks, "block.prismarine_bricks", 0},
    {Block_Types::Dark_Prismarine, "block.dark_prismarine", 0},
    {Block_Types::Sea_Lantern, "block.sea_lantern", 0},
    {Block_Types::Eye_Of_Ender, "item.rift_lens", 0},
    {Block_Types::End_Stone_Bricks, "block.end_stone_bricks", 0},
    {Block_Types::Chorus_Fruit, "item.chorus_fruit", 0},
    {Block_Types::Popped_Chorus_Fruit, "item.popped_chorus", 0},
    {Block_Types::Purpur_Block, "block.purpur_block", 0},
    {Block_Types::Legacy_Purpur_Perch, "block.purpur_block", 0},
    {Block_Types::Purpur_Pillar, "block.purpur_pillar", 0},
    {Block_Types::Purpur_Slab, "block.purpur_slab", 0},
    {Block_Types::Purpur_Stairs, "block.purpur_stairs", 0},
    {Block_Types::Chorus_Plant, "block.chorus_plant", 0},
    {Block_Types::Glowstone, "block.glowstone", 0},
    {Block_Types::Glowstone_Dust, "item.glowstone_dust", 0},
    {Block_Types::Nether_Quartz, "block.nether_quartz_ore", 0},
    {Block_Types::Quartz_Crystal, "block.quartz_crystal", 0},
    {Block_Types::Quartz_Block, "block.quartz_block", 0},
    {Block_Types::Chiseled_Quartz, "block.chiseled_quartz", 0},
    {Block_Types::Quartz_Pillar, "block.quartz_pillar", 0},
    {Block_Types::Quartz_Slab, "block.quartz_slab", 0},
    {Block_Types::Quartz_Stairs, "block.quartz_stairs", 0},
    {Block_Types::Nether_Brick_Slab, "block.nether_brick_slab", 0},
    {Block_Types::Nether_Brick_Stairs, "block.nether_brick_stairs", 0},
    {Block_Types::Nether_Brick_Fence, "block.nether_brick_fence", 0},
    {Block_Types::Nether_Wart, "block.nether_wart", 0},
    {Block_Types::Soul_Sand, "block.soul_sand", 0},
    {Block_Types::Nether_Wart_Block, "block.nether_wart_block", 0},
    {Block_Types::Nether_Brick, "block.nether_brick", 0},
    {Block_Types::Nether_Bricks, "block.nether_bricks", 0},
    {Block_Types::Red_Nether_Bricks, "block.red_nether_bricks", 0},
    {Block_Types::Healing_Draught, "block.healing_draught", 0},
    {Block_Types::Healing_Draught_II, "block.healing_draught_ii", 0},
    {Block_Types::Healing_Splash, "block.splash_healing_potion", 0},
    {Block_Types::Healing_Splash_II, "block.splash_healing_potion_ii", 0},
    {Block_Types::Rotten_Flesh, "item.rotten_flesh", 0},
    {Block_Types::Spider_Eye, "item.spider_eye", 0},
    {Block_Types::Fermented_Spider_Eye, "item.fermented_spider_eye", 0},
    {Block_Types::Harming_Draught, "item.harming_draught", 0},
    {Block_Types::Harming_Draught_II, "item.harming_draught_ii", 0},
    {Block_Types::Harming_Splash, "item.harming_splash", 0},
    {Block_Types::Harming_Splash_II, "item.harming_splash_ii", 0},
    {Block_Types::Weakness_Draught, "item.weakness_draught", 0},
    {Block_Types::Weakness_Splash, "item.weakness_splash", 0},
    {Block_Types::Cow_Spawn_Egg, "item.cow_spawn_egg", 1},
    {Fauna_Egg_Items::wolf, "item.wolf_spawn_egg", 1},
    {Fauna_Egg_Items::ocelot, "item.ocelot_spawn_egg", 1},
    {Fauna_Egg_Items::rabbit, "item.rabbit_spawn_egg", 1},
    {Fauna_Egg_Items::squid, "item.squid_spawn_egg", 1},
    {Fauna_Egg_Items::villager, "item.villager_spawn_egg", 1},
    {Fauna_Egg_Items::llama, "item.llama_spawn_egg", 1},
    {Block_Types::Bat_Spawn_Egg, "item.bat_spawn_egg", 1},
    {Block_Types::Pack_Donkey_Spawn_Egg, "item.pack_donkey_spawn_egg", 1},
    {Block_Types::Anchor_Vault, "item.anchor_vault", 1},
    {Block_Types::Chipped_Anvil, "item.anvil.chipped", 1},
    {Block_Types::Damaged_Anvil, "item.anvil.damaged", 1},
    {Horse_Barding::iron, "item.horse_barding.iron", 1},
    {Horse_Barding::gilded, "item.horse_barding.gilded", 1},
    {Horse_Barding::diamond, "item.horse_barding.diamond", 1},
    {Block_Types::Carved_Pumpkin, "item.carved_pumpkin", 1},
    {Block_Types::Pumpkin_Lantern, "item.pumpkin_lantern", 1},
    {Block_Types::Updraft_Draught, "item.updraft_draught", 1},
    {Block_Types::Rift_Mist_Flask, "item.rift_mist_flask", 1},
    {Block_Types::Beacon_Arrow, "item.beacon_arrow", 2},
    {k_life_charm_item, "item.life_charm", 3},
    {Web_Contact::block, "block.mine_cobweb", 3},
    {Animal_Lead::item, "lead.item", 3},
    {Block_Types::Lightning_Rod, "block.lightning_rod", 3},
    {Block_Types::Bell, "block.copper_bell", 3},
    {Block_Types::Lectern, "block.copper_lectern", 3},
    {Block_Types::Scribe_Shelf, "block.scribe_shelf", 3},
    {Block_Types::Copper_Cell, "block.copper_cell", 3},
};
constexpr std::size_t fixed_name_extent() {
    std::size_t n = 0;
    for (const auto& row : fixed_name_rows)
        n = std::max(n, std::size_t(Block_ID(row.type)) + 1);
    return n;
}
constexpr auto fixed_names = [] {
    std::array<Fixed_Name, fixed_name_extent()> result{};
    for (const auto& row : fixed_name_rows) {
        auto& cell = result[Block_ID(row.type)];
        if (!cell.key) cell = {row.key, row.phase}; // first match, even for aliases
    }
    return result;
}();

std::string default_item_name(const Item_Stack& stack, const Block_Properties& props) {
    const auto type = stack.type;
    if(type==Block_Types::Wall_Art) return tr("item.wall_art");
    if(Block_ID(type)==Village::survey_desk_id) return tr("block.survey_desk");
    if(const char* key=Stone_Masonry::label(type)) return tr(key);
    if(const char* key=Sandstone_Set::label(type)) return tr(key);
    if(const char* key=Fish_Food::label(type)) return tr(key);
    if(const int carpet=Wool_Carpet::palette_index(type);carpet>=0)
        return tr(Wool_Carpet::labels[carpet]);
    const auto id = Block_ID(type);
    const auto fixed = id < fixed_names.size() ? fixed_names[id] : Fixed_Name{};
    if(fixed.key && fixed.phase==0) return tr(fixed.key);
    if(type==Block_Types::Weakness_Draught_Extended || type==Block_Types::Weakness_Splash_Extended)
        return tr("item.weakness."+std::to_string(unsigned(type)));
    if(fixed.key && fixed.phase==1) return tr(fixed.key);
    if(is_lingering(type)) return tr("item.lingering."+std::to_string(unsigned(type)));
    if(fixed.key && fixed.phase==2) return tr(fixed.key);
    if(Arrow_Ammo::tipped(type)) return tr("item.tipped."+std::to_string(unsigned(type)));
    if(fixed.key && fixed.phase==3) return tr(fixed.key);
    if(Detector_Rail::detector(type)) return tr("block.detector_rail");
    if(Powered_Rail::is(type)) return tr("block.powered_rail");
    if(const char* key=Familiar_Item_Names::key(type))
        return tr(key)+(type==k_filled_survey_map?" #"+std::to_string(stack.survey_id):"");
    return props.name;
}
} // namespace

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
        ? default_item_name(stack, props) : stack.custom_name;
    if(stack.type==k_draft_book)display_name=tr("book.draft");
    if(stack.type==k_signed_book){
        display_name=stack.book?std::string(Player_Book::title(*stack.book)):tr("book.signed");
        if(stack.book){
            const auto generation=Player_Book::generation(*stack.book);
            if(generation==1)display_name+=" ("+tr("book.copy1")+")";
            if(generation==2)display_name+=" ("+tr("book.copy2")+")";
        }
    }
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
    if(stack.leather_color&&valid_leather_color(stack)){
        static constexpr const char* sprites[]={"oc_leather_neutral_helmet","oc_leather_neutral_chestplate","oc_leather_neutral_leggings","oc_leather_neutral_boots"};
        const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
        const auto index=unsigned(stack.type)-unsigned(Block_Types::Leather_Helmet);
        if(atlas&&index<4&&atlas->has_sprite(sprites[index])){
            slot.icon_uv=atlas->get_uv_coords(sprites[index]);
            // Keep the darkest explicit RGB visible against a dark inventory background.
            const auto c=stack.leather_color;
            slot.icon_tint=glm::vec4((16.f+float((c>>16)&255u))/271.f,(16.f+float((c>>8)&255u))/271.f,(16.f+float(c&255u))/271.f,1.f);
        }
    }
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
