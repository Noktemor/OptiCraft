#pragma once
#include "entities/player/Inventory.h"
#include "entities/player/Poisonous_Potato.h"
#include "world/crafting/Mushroom_Blocks.h"
#include "world/crafting/Hay_Bale.h"
#include "world/crafting/Soil_Blocks.h"
#include "world/blocks/Packed_Ice.h"
#include "world/blocks/Bone_Block.h"
#include "world/blocks/Lily_Pad.h"
#include "world/blocks/Trophy_Head.h"
#include "world/crafting/Double_Flower.h"
#include "world/crafting/Flint_Harvest.h"
#include "world/blocks/Glass_Panes.h"
#include "world/blocks/Bookshelf.h"
#include "world/blocks/Coal_Block.h"
#include "world/crafting/Metal_Items.h"
#include "world/blocks/Chainmail_Armor.h"
#include "world/crafting/Clay_Items.h"

// Presentation keys only. Recipe/catalog names and item IDs are permanent.
namespace Familiar_Item_Names {
inline constexpr const char* key(Block_Types type) noexcept {
    if(Chainmail_Armor::is(type))return Chainmail_Armor::labels[unsigned(type)-Chainmail_Armor::first];
    if(Glass_Panes::colored_pane(type))return Glass_Panes::names[unsigned(type)-Glass_Panes::pane_first];
    switch(type){
    case Block_Types::Flint_And_Steel:return "item.flint_and_steel";
    case Block_Types::Dried_Kelp_Block:return "block.dried_kelp";
    case Block_Types::Dried_Kelp:return "item.dried_kelp";
    case Trophy_Head::zombie:return "block.zombie_head";
    case Trophy_Head::skeleton:return "block.skeleton_skull";
    case static_cast<Block_Types>(1336):return "item.dynamite_cart";
    case static_cast<Block_Types>(1337):return "block.emerald_ore";
    case static_cast<Block_Types>(1338):return "block.emerald_block";
    case static_cast<Block_Types>(1339):return "item.magma_cream";
    case static_cast<Block_Types>(1340):return "block.magma";
    case static_cast<Block_Types>(1341):return "block.diamond_block";
    case static_cast<Block_Types>(1342):return "block.lapis_block";
    case static_cast<Block_Types>(1343):return "item.experience_flask";
    case static_cast<Block_Types>(1344):return "block.wall_vine";
    case static_cast<Block_Types>(1346):return "item.fire_charge";
    case Poisonous_Potato::item:return "item.poisonous_potato";
    case Flint_Harvest::item:return "item.flint";
    case Clay_Items::ball:return "item.clay_ball";
    case Clay_Items::brick:return "item.brick";
    case Bookshelf::block:return "block.bookshelf";
    case Coal_Block::block:return "block.coal_block";
    case Metal_Items::iron_nugget:return "block.iron_nugget";
    case Metal_Items::gold_pickaxe:return "item.gold_pickaxe";
    case Metal_Items::gold_axe:return "item.gold_axe";
    case Metal_Items::gold_shovel:return "item.gold_shovel";
    case Metal_Items::gold_sword:return "item.gold_sword";
    case Metal_Items::gold_hoe:return "item.gold_hoe";
    case Double_Flower::long_grass:return "block.long_grass";
    case Double_Flower::large_fern:return "block.large_fern";
    case Double_Flower::sunflower:return "block.sunflower";
    case Double_Flower::peony:return "block.peony";
    case Double_Flower::rose_bush:return "block.rose_bush";
    case Lily_Pad::block:return "block.lily_pad";
    case Bone_Block::block:return "block.bone_block";
    case Packed_Ice::block:return "block.packed_ice";
    case Soil_Blocks::podzol:return "block.podzol";
    case Soil_Blocks::coarse_dirt:return "block.coarse_dirt";
    case Hay_Bale::block:return "block.hay_bale";
    case Mushroom_Growth::mycelium:return "block.mycelium";
    case Mushroom_Growth::stem:return "block.mushroom_stem";
    case Mushroom_Growth::red_cap:return "block.red_mushroom_cap";
    case Mushroom_Growth::brown_cap:return "block.brown_mushroom_cap";
    case Block_Types::Wooden_Bowl:return "block.wooden_bowl";
    case Block_Types::Mushroom_Stew:return "block.mushroom_stew";
    case Block_Types::Forest_Stew:return "block.forest_stew";
    case k_blank_survey_map:return "survey.empty";
    case k_filled_survey_map:return "survey.title";
    default:return nullptr;
    }
}
}
