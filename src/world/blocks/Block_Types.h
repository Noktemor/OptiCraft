//
// Created by noktemor on 28.03.2026.
//

#ifndef OPTICRAFT_BLOCK_TYPES_H
#define OPTICRAFT_BLOCK_TYPES_H

#include "utils/configs/Config_World.h"
#include <string>
#include <cstdint>
#include <array>
#include <glm/glm.hpp>
#include <vector>

using Block_ID = uint16_t;

// Именованные ID для блоков, на которые ссылается C++ код напрямую (генерация мира, физика и т.д.).
// Ёмкость реестра (см. Block_Registry) больше не привязана к этому enum — id 11 и выше можно
// добавлять чисто через assets/blocks.json без изменения C++ и без пересборки под новый Count.
enum class Block_Types : Block_ID {
    Scribe_Shelf = 1276, Trail_Saddle = 1277, Root_Guide = 1278, Beacon_Arrow = 1279, Updraft_Draught = 1280,
    Air = 0,
    Grass = 1,
    Dirt = 2,
    Cobblestone = 3,        // булыжник: выпадает из камня, в печи даёт камень
    Sand = 4,
    Stone = 5,
    Oak_Leaf = 6,
    Water = 7,
    // 8 — динамит (раньше был зарезервирован под будущий персистентный ID).
    Rose = 9,
    Tall_Grass = 10,
    Sun_Stone = 11,

    Red_Sand = 12,
    Gravel = 13,
    Snow_Block = 14,
    Birch_Log = 15,
    Birch_Leaves = 17,
    Spruce_Log = 18,
    Spruce_Planks = 19,
    Spruce_Leaves = 20,
    Jungle_Log = 21,
    Jungle_Leaves = 23,
    Acacia_Log = 24,
    Acacia_Leaves = 26,
    Slimewood_Log = 27,
    Slimewood_Leaves = 28,
    Fern = 30,
    Flower = 31,
    Moss = 32,
    Mushroom = 33,
    Root = 34,
    Glow_Berry = 35,
    Mossy_Stone = 36,
    Iron_Ore = 37,
    Gold_Ore = 38,
    Rare_Mineral = 39,
    Cave_Crystal = 40,
    Slime_Grass = 41,
    Slime_Block = 42,
    Deep_Stone = 43,
    Lava = 44,              // лава: жидкость (см. blocks.json), светит уровнем 5
    Cave_Vine = 45,
    Mud = 46,
    Wet_Stone = 47,
    Cloud_Stone = 48,
    Ice = 49,

    // Блоки-контейнеры ("блок внутри блока" — см. Block_Entity.h): у каждого из них есть
    // Block_Entity с инвентарём, который живёт отдельно от самого Chunk_Block_Grid.
    Hopper = 419,
    Chest = 50,
    Crafting_Table = 51,
    Furnace = 52,

    // Предметы, которых нет в мире как блоков (в этом движке предмет = запись реестра блоков,
    // отдельного реестра предметов нет — см. Item_Stack в Inventory.h). id совпадают с blocks.json.
    Raw_Porkchop = 53,
    Cooked_Porkchop = 54,
    Charcoal = 55,
    Oak_Log = 56,           // целый ствол дуба (раньше было "Oak Wood" с id 5)

    // Земледелие. Стадии роста — отдельные блоки (так проще рисовать флору и хранить в чанках).
    Tamped_Path = 1054,
    Wooden_Bowl = 1055, Forest_Stew = 1056, Fish_Chowder = 1057,
    Beetroot_Seeds = 1058, Beetroot = 1059,
    Beetroot_Crop_0 = 1060, Beetroot_Crop_1 = 1061, Beetroot_Crop_2 = 1062, Beetroot_Crop_3 = 1063,
    Beetroot_Soup = 1064, Pumpkin_Pie = 1065, Gold_Nugget = 1066, Golden_Carrot = 1067,
    Cocoa_Beans = 1068, Cookie = 1069, Cocoa_Pod_First = 1070, Cocoa_Pod_Last = 1081,
    Raw_Mutton = 1177, Cooked_Mutton = 1178, Wayfarer_Compass = 1179, Solar_Clock = 1180,
    Soot_Ink = 1230, Quill_Draft = 1231, Sealed_Book = 1232, Frost_Sheet = 1233,
    Raw_Rabbit = 1082, Cooked_Rabbit = 1083, Rabbit_Hide = 1084, Rabbit_Foot = 1085,
    Rabbit_Stew = 1086, Brown_Mushroom = 1087, Mushroom_Stew = 1088, Dandelion = 1089,
    Glistering_Melon = 1090, Healing_Draught = 1091, Healing_Draught_II = 1092,
    Healing_Splash = 1093, Healing_Splash_II = 1094,
    Nether_Wart = 1095, Soul_Sand = 1096,
    Nether_Wart_0 = 1097, Nether_Wart_1 = 1098, Nether_Wart_2 = 1099, Nether_Wart_3 = 1100,
    Nether_Wart_Block = 1101, Nether_Brick = 1102, Nether_Bricks = 1103, Red_Nether_Bricks = 1104,
    Spider_Eye = 1105, Fermented_Spider_Eye = 1106,
    Harming_Draught = 1107, Harming_Draught_II = 1108, Harming_Splash = 1109, Harming_Splash_II = 1110,
    Quartz_Crystal = 1111, Quartz_Block = 1112, Chiseled_Quartz = 1113, Quartz_Pillar = 1114,
    Quartz_Slab = 1115, Quartz_Stairs = 1116, Nether_Brick_Slab = 1117,
    Nether_Brick_Stairs = 1118, Nether_Brick_Fence = 1119, Rotten_Flesh = 1120,
    Glowstone = 1121, Glowstone_Dust = 1122,
    Prismarine_Shard = 1123, Prismarine_Crystals = 1124, Prismarine = 1125,
    Prismarine_Bricks = 1126, Dark_Prismarine = 1127, Sea_Lantern = 1128,
    End_Stone_Bricks = 1129, Chorus_Fruit = 1130, Popped_Chorus_Fruit = 1131,
    Purpur_Block = 1132, Purpur_Pillar = 1133, Purpur_Slab = 1134, Purpur_Stairs = 1135, Chorus_Plant = 1136,
    Legacy_Purpur_Perch = 1137, Legacy_Shell_Fragment = 1138, Legacy_Bolt_Fragment = 1139,
    Black_Dye = 462,
    Farmland = 59,          // грядка (сухая)
    Farmland_Wet = 60,      // грядка рядом с водой (только вид; рост считает Crop_Manager)
    Wild_Farmland = 61,     // дикая грядка из генерации мира — исчезает, когда урожай собран
    Wheat_Crop_0 = 62, Wheat_Crop_1 = 63, Wheat_Crop_2 = 64, Wheat_Crop_3 = 65,
    Carrot_Crop_0 = 66, Carrot_Crop_1 = 67, Carrot_Crop_2 = 68, Carrot_Crop_3 = 69,

    // Предметы и материалы.
    Bone = 612, Bone_Meal = 613, Bread = 614, Potato = 615, Baked_Potato = 616,
    Potato_Crop_0 = 617, Potato_Crop_1 = 618, Potato_Crop_2 = 619, Potato_Crop_3 = 620,
    Raw_Chicken = 621, Cooked_Chicken = 622, Feather = 623, Egg = 624, Chicken_Spawn_Egg = 625,
    Raw_Fish = 626, Cooked_Fish = 627,
    Gunpowder = 628, Rift_Crystal = 629, Slimeball = 630, Sugar = 631, SporeCrawler_Spawn_Egg = 632, RiftScarab_Spawn_Egg = 633, Witch_Spawn_Egg = 634, Slime_Spawn_Egg = 635,
    Wheat_Seeds = 70,
    Wheat = 71,
    Carrot = 72,
    Raw_Beef = 73,
    Cooked_Beef = 74,
    Raw_Horse_Meat = 75,
    Cooked_Horse_Meat = 76,
    Stick = 77,
    Iron_Ingot = 78, Iron_Block = 257,
    Gold_Ingot = 79,
    Diamond = 80,
    Diamond_Ore = 81,
    // Инструменты 82..101 — см. blocks.json (4 материала x 5 видов).
    // Броня 102..105 — см. blocks.json (поле "armor_slot").
    Iron_Helmet = 102,
    Iron_Chestplate = 103,
    Iron_Leggings = 104,
    Iron_Boots = 105,

    // Саженец ели: ставится игроком на землю/дёрн, растёт в 1x1 / 2x2 / 3x3 группы (Sapling_Manager).
    Spruce_Sapling = 124,

    // Факел: тонкий светящийся блок (уровень света 10), не твёрдый, пропускает свет.
    Torch = 125,

    // Dyeing / mob interaction: stable IDs from assets/blocks.json.
    Enchanting_Table_I = 501,
    Lapis_Ore = 502, Lapis_Lazuli = 503, Experience_Orb = 504,
    Sugar_Cane = 505, Paper = 506, Book = 507,
    // Registered enchanting tiers.
    Enchanting_Table_II = 508, Enchanting_Table_III = 509, Enchanting_Table_IV = 510,
    Anvil = 678, Enchanted_Book = 679, Chipped_Anvil = 1257, Damaged_Anvil = 1258,
    Shears = 439,
    Pig_Spawn_Egg = 491,
    Cow_Spawn_Egg = 492,
    Sheep_Spawn_Egg = 493,
    Horse_Spawn_Egg = 494,
    Zombie_Spawn_Egg = 495,
    Skeleton_Spawn_Egg = 496,
    Spider_Spawn_Egg = 497,
    Stone_Colossus_Spawn_Egg = 498,
    Shadow_Stalker_Spawn_Egg = 499,
    Knight_Spawn_Egg = 500,
    Moon_Princess_Spawn_Egg = 610,
    Sun_Princess_Spawn_Egg = 611,

    // Цветы для естественной генерации и красителей.
    Cornflower = 440, Orange_Tulip = 441, Pink_Tulip = 442, White_Tulip = 443,
    Lilac = 444, Oxeye_Daisy = 445, Azure_Bluet = 446,

    // Каменные ступеньки и полублок: не куб, а набор боксов (см. Block_Shapes.h).
    Stone_Stairs = 126,
    Stone_Slab = 127,

    // Саженцы остальных деревьев: растут в одиночное дерево своего вида (Sapling_Manager).
    Oak_Sapling = 128,
    Birch_Sapling = 129,
    Jungle_Sapling = 130,
    Acacia_Sapling = 131,
    Slimewood_Sapling = 132,
    // Доски слизового дерева (раньше рецепт по ошибке давал доски дуба).
    Slimewood_Planks = 133,
    // Яблоко: падает с листвы дуба, съедобно.
    Apple = 134,
    // Зелья-шарики: бросаются ПКМ в мобов (или в землю). Эффект — см. Status_Effects.cpp.
    Potion_Regeneration = 135,
    Potion_Speed = 136,
    Potion_Jump = 137,
    Potion_Slowness = 636,
    Alchemy_Station = 637, Alchemy_Base = 638, Potion_Poison = 639, Potion_Resistance = 640,
    Potion_Regeneration_II = 641, Potion_Speed_II = 642, Potion_Jump_II = 643,
    Fishing_Rod = 810, Woven_Cord = 811, Banded_Shield = 812, Rail_Cart = 813, Empty_Flask = 814, Water_Flask = 815, Cinder_Salt = 816,
    Extended_Drink_First = 820, Extended_Drink_Last = 829,
    Extended_Splash_First = 830, Extended_Splash_Last = 839,
    Crested_Whistler_Spawn_Egg = 840,
    Rift_Airfoil = 841, Wind_Capsule = 842,
    Rift_Coffer = 843, Row_Boat = 924, Armor_Display = 925, Item_Frame = 926, Wall_Art = 1176,
    Copper_Cell = 965, Detector_Rail = 966, Detector_Rail_On = 967,
    Powered_Rail = 968, Powered_Rail_On = 969, Copper_Resonator = 970, Activator_Rail = 971, Activator_Rail_On = 972, Tension_Hook = 973, Tension_Thread = 974, Memory_Lantern = 975, Memory_Lantern_On = 976, Amber_Resin = 977, Signal_Target = 978, Echo_Sensor = 979, Tuned_Echo = 980, Echo_Crystal = 981, Copper_Assembler = 982, Signal_Chest = 983,
    Record_Player = 927, Dawn_Disc = 928, Rift_Disc = 929, Cinder_Disc = 930, Mob_Name_Tag = 936, Golden_Apple = 937, Enchanted_Golden_Apple = 938, Iron_Bucket = 939, Milk_Bucket = 940, Water_Bucket = 941, Lava_Bucket = 942, Cake = 943,
    Pumpkin_Seeds = 944, Melon_Seeds = 945, Pumpkin = 946, Melon = 947, Melon_Slice = 948,
    Pumpkin_Stem_0 = 949, Pumpkin_Stem_1 = 950, Pumpkin_Stem_2 = 951, Pumpkin_Stem_3 = 952,
    Melon_Stem_0 = 953, Melon_Stem_1 = 954, Melon_Stem_2 = 955, Melon_Stem_3 = 956, Carved_Pumpkin = 957, Pumpkin_Lantern = 958,
    Bow = 644, Arrow = 645, Snowball = 646, Potion_Slowness_II = 647, Potion_Poison_II = 648, Potion_Resistance_II = 649,

    Potion_Breath = 650, Potion_Breath_II = 651, Potion_Fireward = 652, Potion_Fireward_II = 653,
    Drink_First = 654, Drink_Last = 669,
    Potion_Veil = 670, Potion_Veil_II = 671, Potion_Night = 672, Potion_Night_II = 673,
    Drink_Extra_First = 674, Drink_Extra_Last = 677,
    // Уголь: предмет (топливо, рецепты) и руда (даёт Coal, кирка из дерева).
    Coal = 138,
    Coal_Ore = 139,
    // Медь: руда (даёт сырую медь 2..8 штук) и сама сырая медь (самородок) и слиток.
    Copper_Ore = 140,
    Raw_Copper = 141,
    Copper_Ingot = 142,
    // Кожа (падает с коров и лошадей) и броня из неё, алмаза и золота.
    Leather = 143,
    Leather_Helmet = 144,
    Leather_Chestplate = 145,
    Leather_Leggings = 146,
    Leather_Boots = 147,
    Diamond_Helmet = 148,
    Diamond_Chestplate = 149,
    Diamond_Leggings = 150,
    Diamond_Boots = 151,
    Gold_Helmet = 152,
    Gold_Chestplate = 153,
    Gold_Leggings = 154,
    Gold_Boots = 155,

    // Медный провод: блок-пластинка 1/16 толщиной на всю клетку. Ставится только на твёрдую
    // опору снизу (см. Logic_Manager); без опоры отрывается и падает предметом.
    Copper_Wire = 156,
    // Медная логика (см. Logic_Manager): рычаг и кнопка, зажиматель сигнала (инвертор) и
    // повторитель. Пары On/Off — разные типы блоков, чтобы состояние было видно по текстуре.
    Lever = 157,
    Lever_On = 158,
    Button = 159,
    Button_Pressed = 160,
    Signal_Clamp = 161,        // горит: выдаёт сигнал, пока опора без сигнала
    Signal_Clamp_Off = 162,
    Repeater = 163,            // выключен
    Repeater_On = 164,         // выдаёт сигнал вперёд

    // Copper logic prototype (IDs above the JSON driven catalog). Direction: bits 0..1 (N/E/S/W);
    // active_bit=8: observer pulse, piston extension. The head is an independent block.
    Observer = 511,
    Piston = 512,
    Sticky_Piston = 513,
    Piston_Head = 514,
    Copper_Lamp = 515,
    Copper_Lamp_On = 516,
    Copper_Meter = 680,
    Copper_Dispenser = 681, Copper_Dropper = 682, Copper_Daylight = 683,
    Dungeon_Spawner = 684, // Руническая клетка: активирует охранников подземелья.
    Lightning_Rod = 1281, Bat_Spawn_Egg = 1282,
    Bell = 425, Lectern = 427,
    Mine_Rail = 415, Mine_Lantern = 416, // Рельсы и фонарь заброшенных шахт.

    // Мантийный камень: нижний слой мира, нельзя сломать и взорвать (аналог бедрока).
    Mantle_Stone = 165,
    // Дополнительные виды древесины для новых природных зон.
    Beech_Log = 166, Beech_Leaves = 167,
    Redwood_Log = 168, Redwood_Leaves = 169,
    Mangrove_Log = 170, Mangrove_Leaves = 171,
    Willow_Log = 172, Willow_Leaves = 173,
    Skywood_Log = 174, Skywood_Leaves = 175,
    Glowwood_Log = 176, Glowwood_Leaves = 177,
    Baobab_Log = 178, Baobab_Leaves = 179,
    Palm_Log = 180, Palm_Leaves = 181,
    Cherry_Log = 217, Cherry_Leaves = 218,
    Aspen_Log = 221, Aspen_Leaves = 222,

    // Морские, болотные, пустынные и небесные растения.
    Kelp = 182, Sea_Grass = 183,
    Coral_Brain = 184, Coral_Branch = 185, Coral_Tube = 186, Coral_Fan = 187,
    Sea_Anemone = 188, Cattail = 189, Reed = 190,
    Cactus = 191, Dry_Bush = 192,
    Glow_Bloom = 193, Sky_Vine = 194, Sky_Flower = 195,
    Mangrove_Root = 196, Bog_Grass = 197, Blue_Orchid = 198,
    Dead_Bush = 199, Wildflower = 200,

    // Доски каждого нового вида дерева: полноценные предметы для строительных рецептов.
    Beech_Planks = 201, Redwood_Planks = 202, Mangrove_Planks = 203,
    Willow_Planks = 204, Skywood_Planks = 205, Glowwood_Planks = 206,
    Baobab_Planks = 207, Palm_Planks = 208, Cherry_Planks = 219,
    Aspen_Planks = 223,

    // Саженцы новых пород: их рост обслуживает Sapling_Manager.
    Beech_Sapling = 209, Redwood_Sapling = 210, Mangrove_Sapling = 211,
    Willow_Sapling = 212, Skywood_Sapling = 213, Glowwood_Sapling = 214,
    Baobab_Sapling = 215, Palm_Sapling = 216, Cherry_Sapling = 220,
    Aspen_Sapling = 224,

    // Деревянные ступеньки и полублоки всех 16 пород (IDs 225..256).
    Oak_Stairs = 225, Oak_Slab = 226,
    Birch_Stairs = 227, Birch_Slab = 228,
    Spruce_Stairs = 229, Spruce_Slab = 230,
    Jungle_Stairs = 231, Jungle_Slab = 232,
    Acacia_Stairs = 233, Acacia_Slab = 234,
    Slimewood_Stairs = 235, Slimewood_Slab = 236,
    Beech_Stairs = 237, Beech_Slab = 238,
    Redwood_Stairs = 239, Redwood_Slab = 240,
    Mangrove_Stairs = 241, Mangrove_Slab = 242,
    Willow_Stairs = 243, Willow_Slab = 244,
    Skywood_Stairs = 245, Skywood_Slab = 246,
    Glowwood_Stairs = 247, Glowwood_Slab = 248,
    Baobab_Stairs = 249, Baobab_Slab = 250,
    Palm_Stairs = 251, Palm_Slab = 252,
    Cherry_Stairs = 253, Cherry_Slab = 254,
    Aspen_Stairs = 255, Aspen_Slab = 256,

    // Динамит: взрывается по сигналу медной логики (соседний включённый узел).
    Dynamite = 8,

    White_Wool = 261, // шерсть из овцы; прочие новые блоки описаны в assets/blocks.json

    Nether_Rock = 517, Basalt = 518, End_Stone = 519, Obsidian = 520,
    Nether_Portal = 521, End_Portal_Frame = 522, End_Portal = 523,
    Nether_Ember = 524,
    // Nether's five ecology palettes and local rare resources (stable saved IDs).
    Bloodroot_Soil = 685, Azure_Spore_Soil = 686, Cinder_Ash = 687, Echo_Sand = 688,
    Scoria = 689, Blackglass = 690, Nether_Quartz = 691,
    Ember_Fungus_Stem = 692, Ember_Fungus_Crown = 693,
    Azure_Fungus_Stem = 694, Azure_Fungus_Crown = 695,
    Glow_Shard = 696, Ancient_Alloy_Ore = 697, Nether_Fossil = 698,
    Flint_And_Steel = 525, Eye_Of_Ender = 526, End_Portal_Frame_Filled = 527,
    Dried_Kelp_Block = 528, Fire = 529,
    Dried_Kelp = 1355,
    Fletching_Table = 530, Hunter_Bench = 531, Smoker = 532,
    Composter = 533, Smithing_Table = 534, Emerald = 535,

    Sponge = 932, Wet_Sponge = 933,
    Rift_Mist_Flask = 984,
    Lingering_First = 985, Lingering_Last = 1014,
    Thorn_Crown = 1015,
    Sun_Halo = 1016,
    Moon_Mantle = 1017,
    Moon_Amulet = 1018,

    Anchor_Vault = 1237, Pack_Donkey_Spawn_Egg = 1238,
    Weakness_Draught = 1239, Weakness_Splash = 1240,
    Amber_Festival_Light = 1241, Azure_Festival_Light = 1242, Ruby_Festival_Light = 1243,
    Might_Draught = 1244, Might_Draught_II = 1245, Might_Draught_Extended = 1246,
    Might_Splash = 1247, Might_Splash_II = 1248, Might_Splash_Extended = 1249,
    Might_Lingering = 1250, Might_Lingering_II = 1251, Might_Lingering_Extended = 1252,
    Might_Arrow = 1253, Might_Arrow_II = 1254, Might_Arrow_Extended = 1255,
    Infested_Stone = 1256,
    Knight_Challenge_Seal = 1259, // retired; kept as an inert legacy inventory item
    Rift_Watch_Sigil = 1260, Rift_Watch_Core = 1261,
    Weakness_Draught_Extended = 1262, Weakness_Splash_Extended = 1263,
    Weakness_Lingering = 1264, Weakness_Lingering_Extended = 1265,
    Weakness_Arrow = 1266, Weakness_Arrow_Extended = 1267,
    Healing_Lingering = 1268, Healing_Lingering_II = 1269,
    Harming_Lingering = 1270, Harming_Lingering_II = 1271,
    Healing_Arrow = 1272, Healing_Arrow_II = 1273,
    Harming_Arrow = 1274, Harming_Arrow_II = 1275,

    Count = 257 // старый размер именованной части enum, НЕ предел реестра
};

// Максимальная ёмкость реестра блоков: данные из blocks.json могут занимать любые id в этом
// диапазоне, включая id, для которых нет именованной константы в Block_Types.
// Block_ID — uint16_t, поэтому различных id не может быть больше 65536. Фиксированные таблицы
// по id (флаги свойств, плоские кэши) рассчитаны на весь диапазон; таблицы, растущие с числом
// блоков (свойства, GPU-LUT), — по Block_Registry::id_capacity().
inline constexpr size_t k_max_block_types = 65536;

// Вид инструмента. Для БЛОКА поле effective_tool говорит, каким инструментом он копается быстрее.
// Weapon — оружие, которое ничего не копает (нож, копьё, булава, трезубец...): blocks.json "tool": "weapon".
enum class Tool_Type : uint8_t { None = 0, Pickaxe, Axe, Shovel, Sword, Hoe, Weapon };

// Слот брони игрока. None — предмет не броня. Для блока/предмета поле armor_slot из blocks.json.
enum class Armor_Slot : uint8_t { None = 0, Head, Chest, Legs, Feet };
constexpr size_t k_armor_slot_count = 4;

enum class Block_Mesh_Type : uint8_t {
    Solid = 0,
    Flora = 1,
    Liquid = 2,
    // Не куб: геометрия из боксов формы (Block_Shape), отдельный буфер мешера.
    Shaped = 3
};

// Форма блока с Mesh_Type::Shaped. Stairs: нижняя половина на всю клетку, верхняя половина
// со стороны, куда направлен meta (Block_Meta::facing_*). Slab: только нижняя половина.
enum class Block_Shape : uint8_t {
    None = 0,
    Slab = 1,
    Stairs = 2,
    Plate = 3,  // пластинка 1/16 толщиной на всю клетку (повторитель)
    Button = 4, // кнопка 6x4 пикселя, вынос 2px (нажата: 1px), крепление как в Logic_Manager
    Wire = 5,   // тонкий соединяемый провод: прямой стержень, узел на поворотах, крепление к стенам
    Fence = 6, Wall = 7, FenceGate = 8,
    Door = 9, Trapdoor = 10, PressurePlate = 11,
    Pane = 12, Ladder = 13, Carpet = 14, SnowLayer = 15,
    Sign = 16, HangingSign = 17, Rail = 18, Chain = 19,
    Lantern = 20, Cauldron = 21, Hopper = 22,
    Bed = 23, Candle = 24, Rod = 25, FlowerPot = 26,
    Bell = 27, Grindstone = 28, Lectern = 29,
    TorchPost = 30,
    PistonHead = 31,
    LeverPost = 32,
    Banner = 33,
    Cake = 34,
    CopperTorchPost = 35,
    TensionHook = 36, TensionThread = 37,
    TampedPath = 38,
    CocoaFirst = 39, CocoaLast = 50,
    LilyPad = 51, TrophyHead = 52,
    Count = 53
};

enum class Block_Mesh_Style : uint8_t {
    Block = 0,
    XStyle = 1
};

enum class Block_State : uint8_t {
    Solid = 0,
    Liquid = 1,
    Gas = 2
};

inline constexpr bool shared_chest_block(Block_Types type) {
    return type==Block_Types::Chest||type==Block_Types::Signal_Chest;
}

// --- Метаданные блока (1 байт на блок, хранятся разреженно — см. Chunk_Block_Grid) ---------
//   биты 0..1 — "направление": для Axis-блоков (бревно) 0 = вертикально (Y), 1 = вдоль X,
//               2 = вдоль Z; для Facing-блоков (печь, сундук, верстак) — в какую
//               сторону смотрит лицевая грань: 0 = -Z, 1 = +X, 2 = +Z, 3 = -X;
//   бит 3     — "активен" (печь горит): включает набор active_texture из blocks.json.
namespace Block_Meta {
    constexpr uint8_t direction_mask = 0x03;
    constexpr uint8_t active_bit = 0x08;

    constexpr uint8_t axis_y = 0, axis_x = 1, axis_z = 2;
    // Жидкости (Fluid_Simulator): биты 0..2 — уровень (0 = источник, 1..7 = течение, чем больше
    // число, тем тоньше слой), бит 3 — "падающая" вода (над ней тоже вода). meta = 0 у жидкости
    // всегда значит "источник", поэтому море из генератора мира не хранит метаданных вообще.
    constexpr uint8_t fluid_level_mask = 0x07;
    constexpr uint8_t fluid_falling_bit = 0x08;

    constexpr uint8_t facing_north = 0, facing_east = 1, facing_south = 2, facing_west = 3; // -Z,+X,+Z,-X
}

// Индексы граней в таблицах текстур: +X, -X, +Y, -Y, +Z, -Z.
namespace Block_Face {
    constexpr int pos_x = 0, neg_x = 1, pos_y = 2, neg_y = 3, pos_z = 4, neg_z = 5;
    constexpr int count = 6;
}

enum class Block_Orientation : uint8_t {
    None = 0,   // одинаково со всех сторон (или сторона задаётся только текстурами)
    Axis = 1,   // бревно: ось зависит от грани, на которую поставили ("orientation": "axis")
    Facing = 2, // печь/сундук/верстак: лицом к игроку ("orientation": "facing")
    Pattern = 3 // одинаковая текстура с четырьмя поворотами от направления ("orientation": "pattern")
};

// Текстуры граней одного блока в одном состоянии (обычном или активном).
struct Block_Face_Textures {
    glm::vec4 top{0.0f}, side{0.0f}, bottom{0.0f};
    // Лицевая грань для Facing-блоков. Если не задана — лица нет, блок выглядит как обычный.
    glm::vec4 front{0.0f};
    bool has_front = false;
    // Точечные переопределения отдельных граней (ключи north/south/east/west в JSON).
    std::array<glm::vec4, Block_Face::count> override_uv{};
    std::array<bool, Block_Face::count> has_override{};
    // Pattern uses a uniform tile; a half-turn reverses both UV axes.
    // A quarter-turn bit composes the remaining rotation without duplicating art.
    glm::vec4 pattern_half_turn{0.0f};
};

struct Block_Properties {
    std::string name;
    bool is_solid;
    bool is_transparent;
    bool is_opaque;
    bool can_update;
    float hardness;
    Block_Mesh_Type mesh_type;
    Block_Mesh_Style mesh_style;
    Block_State state;

    // hardness < 0 — блок нельзя ломать (как бедрок). Взрыв его тоже не трогает.
    bool unbreakable() const { return hardness < 0.0f; }

    // UV-прямоугольники (u_min,v_min,u_max,v_max), уже разрешённые из
    // "atlas"+имя спрайта в blocks.json через Atlas_Registry на этапе
    // загрузки (см. Block_Registry::load_from_file) — ни Chunk.cpp, ни
    // что-либо ещё в рендере НЕ обращается к атласу по индексу напрямую,
    // только читает готовый прямоугольник отсюда. Так один блок может
    // ссылаться на спрайт произвольного пиксельного размера (не 16x16),
    // и в будущем — даже из разных атласов на разные грани, если понадобится.
    glm::vec4 uv_top{0.0f};    // Для верхней грани (трава)
    glm::vec4 uv_side{0.0f};   // Для боковых граней
    glm::vec4 uv_bottom{0.0f}; // Для нижней грани (корень травы)

    // Уровень испускаемого света, 0..15 (см. Config::max_light_level в Chunk_Manager) —
    // 0 значит "не светится". Sun Stone — первый и пока единственный блок с ненулевым
    // значением; распространение см. Chunk_Manager::propagate_lighting.
    int light_emission = 0;

    // --- Выживание (всё задаётся в blocks.json, значения по умолчанию = "обычный блок") ---
    // Предмет, а не блок: не ставится в мир (см. Block_Interaction), в мире выпавший предмет
    // рисуется плоским спрайтом, а не кубиком.
    bool is_item = false;
    // Еда: сколько очков голода восстанавливает (0 = несъедобно) и насыщение (как в Minecraft).
    int food_points = 0;
    float food_saturation = 0.0f;
    // Что выпадает при добыче в Survival: -1 = сам блок, 0 = ничего, >0 = id другого блока/предмета.
    int drop_id = -1;
    int drop_count = 1;
    // Если > drop_count: количество дропа — случайное от drop_count до drop_count_max (включительно).
    // Из blocks.json: "drop_count_max" (медная руда: 2..8).
    int drop_count_max = 0;
    float drop_chance = 1.0f;
    // Время добычи голыми руками в секундах. < 0 = считается из hardness
    // (см. Config::survival_break_seconds_per_hardness), 0 = мгновенно.
    float break_time = -1.0f;

    // Взрывоустойчивость: сколько "силы" взрыва блок гасит на своём пути (шкала как в Minecraft:
    // земля 0.5, камень 6, обсидиан 1200, вода 100). Задаётся в blocks.json полем
    // "blast_resistance"; если поля нет — считается из hardness (hardness * 5, у жидкостей 100).
    // Алгоритма взрыва пока нет: параметр читается через get_block_props(...).blast_resistance
    // или быстрой таблицей Block_Registry::blast_resistance_table().
    float blast_resistance = -1.0f;

    // --- Жидкости (имеют смысл только при state == Liquid; blocks.json: fluid_*) ---
    // Как в Minecraft: вода растекается раз в 5 тиков (0.25 с) и теряет 1 уровень на блок,
    // из двух соседних источников над твёрдым блоком получается новый источник.
    int fluid_tick_delay = 5;        // тиков (1 тик = Config::fluid_tick_seconds) между шагами
    int fluid_drop_off = 1;          // на сколько падает уровень за блок растекания (вода 1, лава 2)
    int fluid_slope_distance = 4;    // как далеко (в блоках) течение ищет ближайший обрыв
    bool fluid_infinite = true;      // два соседних источника порождают третий

    // --- Инструменты (всё из blocks.json; у обычных блоков нули) ---
    int max_durability = 0;            // > 0 — это инструмент с прочностью, не стакается
    Tool_Type tool_type = Tool_Type::None; // чем является предмет
    int tool_tier = 0;                 // 1 дерево, 2 камень, 3 железо, 4 алмаз
    float tool_speed = 1.0f;           // множитель скорости добычи "своих" блоков
    float attack_damage = 0.0f;        // урон по мобам (0 = как кулак)
    float attack_cooldown = -1.0f;     // секунд между ударами по мобам (<0 = кулак, Config::player_attack_cooldown)
    float speed_damage_scale = 1.0f;   // во сколько раз бонус урона от скорости игрока больше/меньше обычного
    // Импульс игрока при использовании предмета (ПКМ): блоков/с в направлении взгляда. 0 = нет.
    // Из blocks.json: "impulse_speed". Расход прочности — как у инструмента.
    float impulse_speed = 0.0f;
    // Импульс, когда игрок в жидкости (blocks.json: "impulse_speed_water"). < 0 — как impulse_speed.
    // Копьё: сильный на суше и слабый в воде; трезубец наоборот.
    float impulse_speed_water = -1.0f;
    // Пауза между использованиями импульса, секунды ("impulse_cooldown"). < 0 — Config::tool_impulse_cooldown.
    float impulse_cooldown = -1.0f;
    // Броня: слот, в который предмет надевается, и сколько очков защиты даёт (blocks.json: armor_slot, armor_points).
    Armor_Slot armor_slot = Armor_Slot::None;
    int armor_points = 0;
    Tool_Type effective_tool = Tool_Type::None; // для блока: лучший инструмент
    int harvest_tier = 0;              // для блока: минимальный tier кирки, чтобы получить дроп
    bool show_in_creative = true;      // false — не показывать в творческом инвентаре

    // --- Ориентация и состояния (см. Block_Meta) ---
    Block_Orientation orientation = Block_Orientation::None;
    bool has_active_state = false;   // есть отдельный набор текстур "active_texture"
    // Нужно ли вообще читать метаданные при построении меша: у обычных блоков (камень, земля...)
    // ответ "нет", и мешинг идёт по прежнему быстрому пути без единого обращения к карте.
    bool uses_meta = false;
    // Форма для Mesh_Type::Shaped (см. Block_Shapes.h). В конце: позиционная инициализация выше.
    Block_Shape shape = Block_Shape::None;
    Block_Face_Textures textures;         // обычное состояние
    Block_Face_Textures active_textures;  // активное состояние (если has_active_state)
    // Иконка в инвентаре/хотбаре: лицо блока, если оно есть, иначе верхняя грань.
    glm::vec4 uv_icon{0.0f};
    uint8_t chest_art_kind=0; // 1: standard, 2: signal; static material classification

    // UV грани для ЭТИХ метаданных. Возвращает также, нужен ли поворот текстуры на 90°
    // (бревно, лежащее на боку: кора должна идти вдоль ствола).
    const glm::vec4& resolve_face_uv(int face, uint8_t meta, bool& rotate_quarter) const;

    // UV нужной грани; face_direction: +1 = верх (+Y), -1 = низ (-Y), 0 = бок.
    const glm::vec4& get_uv(int face_direction) const {
        if (face_direction == 1) return uv_top;
        if (face_direction == -1) return uv_bottom;
        return uv_side;
    }
};

class Block_Registry {
private:
    // Растёт по мере регистрации блоков (см. set_properties): размер = максимальный id + 1.
    std::vector<Block_Properties> m_properties;
    std::vector<bool> m_reserved;
    Block_ID m_registered_block_count = 0;

    // Плоские таблицы "id -> нужный нам один байт", построенные один раз в конструкторе
    // (см. build_fast_tables) сразу после того, как m_properties окончательно заполнен
    // load_defaults()+load_from_file(). Реестр больше никогда не перезагружается в рантайме
    // (единственный вызов — Block_Registry::get_instance() в конструкторе, один раз за
    // сессию, см. Game.cpp), так что кэш безопасно строить один раз и не инвалидировать.
    //
    // Зачем это вообще нужно: BFS освещения (Chunk_Manager::recompute_lighting и
    // recompute_sky_lighting) на КАЖДЫЙ воксель спрашивает "он прозрачный?" и "он светится?".
    // get_properties(id) возвращает тяжёлую структуру Block_Properties (строка и UV-координаты).
    // Горячие циклы используют компактные ID-индексированные таблицы вместо обращения к ней.
    // Указатель берётся один раз перед обходом, без повторного вызова singleton-геттера.
    std::array<bool, k_max_block_types> m_transparent_flat{};
    // Sky light must pass through liquids even if a data-driven block definition changes
    // its visual transparency. Liquids attenuate the rendered color, not direct skylight.
    std::array<bool, k_max_block_types> m_sky_transparent_flat{};
    std::array<uint8_t, k_max_block_types> m_light_emission_flat{};
    std::array<uint8_t, k_max_block_types> m_is_liquid_flat{};
    std::array<uint8_t, k_max_block_types> m_fluid_passable_flat{};
    std::array<uint16_t, k_max_block_types> m_fluid_tick_delay_flat{};
    std::array<float, k_max_block_types> m_blast_resistance_flat{};
    void build_fast_tables();

    Block_Registry();
    void load_defaults();
    void load_from_file(const std::string& path);
    void set_properties(Block_ID id, const Block_Properties& properties);

public:
    static Block_Registry& get_instance();

    const Block_Properties& get_properties(Block_Types type) const;
    const Block_Properties& get_properties(Block_ID id) const;
    Block_ID get_block_id(const std::string& name) const;
    bool is_reserved(Block_ID id) const;
    // Блок с таким id описан в blocks.json (имя не пустое).
    bool is_known(Block_ID id) const { return id < m_properties.size() && !m_properties[id].name.empty(); }
    // Сколько id сейчас покрыто свойствами: все id >= этого значения — неизвестные (как Air).
    size_t id_capacity() const { return m_properties.size(); }

    // Индекс — Block_ID напрямую (0..255), БЕЗ проверки границ: Chunk_Block_Grid хранит id
    // блока как uint8_t, так что значение, прочитанное из чанка, всегда влезает в [0,255] —
    // ровно размер этих таблиц. Проверка границ, которая есть в get_properties(id), здесь
    // не нужна и не нужен singleton-геттер: вызывающий код один раз берёт указатель на
    // таблицу ДО цикла BFS (get_instance() вызывается один раз, не на каждый воксель).
    const bool* transparent_table() const { return m_transparent_flat.data(); }
    // Dedicated light-transmission table: all liquid blocks pass sky light regardless of
    // their render opacity/transparency flags.
    const bool* sky_transparent_table() const { return m_sky_transparent_flat.data(); }
    const uint8_t* light_emission_table() const { return m_light_emission_flat.data(); }
    const uint8_t* liquid_table() const { return m_is_liquid_flat.data(); }
    const uint8_t* fluid_passable_table() const { return m_fluid_passable_flat.data(); }
    const uint16_t* fluid_tick_delay_table() const { return m_fluid_tick_delay_flat.data(); }
    // Взрывоустойчивость по id блока (см. Block_Properties::blast_resistance).
    const float* blast_resistance_table() const { return m_blast_resistance_flat.data(); }

    // Число id, реально занятых блоками (именованными или чисто data-driven из blocks.json).
    // Используется вместо Block_Types::Count там, где список блоков должен обновляться
    // при правке blocks.json без пересборки движка (например, инвентарь).
    Block_ID get_registered_block_count() const { return m_registered_block_count; }
};

inline const Block_Properties& get_block_props(Block_Types type) {
    return Block_Registry::get_instance().get_properties(type);
}

inline const Block_Properties& get_block_props(Block_ID id) {
    return Block_Registry::get_instance().get_properties(id);
}

#endif //OPTICRAFT_BLOCK_TYPES_H
