#include "world/blocks/Block_Entity.h"
#include "world/blocks/Block_Types.h"
#include "world/structures/Beacon_Logic.h"

Block_Entity_Type block_entity_type_for(Block_Types type) {
    switch (type) {
        case Block_Types::Dungeon_Spawner: return Block_Entity_Type::Mob_Spawner;
        case Beacon_Logic::block: return Block_Entity_Type::Expedition_Beacon;
        case Block_Types::Copper_Dispenser: return Block_Entity_Type::Copper_Dispenser;
        case Block_Types::Copper_Dropper: return Block_Entity_Type::Copper_Dropper;
        case Block_Types::Copper_Assembler: return Block_Entity_Type::Copper_Assembler;
        case Block_Types::Hopper: return Block_Entity_Type::Hopper;
        case Block_Types::Signal_Chest: return Block_Entity_Type::Signal_Chest;
        case Block_Types::Chest:          return Block_Entity_Type::Chest;
        case Block_Types::Scribe_Shelf: return Block_Entity_Type::Scribe_Shelf;
        case Block_Types::Lectern: return Block_Entity_Type::Lectern;
        case Block_Types::Record_Player: return Block_Entity_Type::Record_Player;
        case Block_Types::Rift_Coffer: return Block_Entity_Type::Rift_Coffer;
        case Block_Types::Crafting_Table: return Block_Entity_Type::Crafting_Table;
        case Block_Types::Enchanting_Table_I: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_II: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_III: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_IV: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Anvil:
        case Block_Types::Chipped_Anvil:
        case Block_Types::Damaged_Anvil: return Block_Entity_Type::Anvil;
        case Block_Types::Alchemy_Station: return Block_Entity_Type::Infusion_Station;
        case Block_Types::Furnace:        return Block_Entity_Type::Furnace;
        default:                          return Block_Entity_Type::None;
    }
}

const char* block_entity_type_name(Block_Entity_Type type) {
    switch (type) {
        case Block_Entity_Type::Mob_Spawner: return "mob_spawner";
        case Block_Entity_Type::Copper_Dispenser: return "copper_dispenser";
        case Block_Entity_Type::Copper_Dropper: return "copper_dropper";
        case Block_Entity_Type::Copper_Assembler: return "copper_assembler";
        case Block_Entity_Type::Hopper: return "hopper";
        case Block_Entity_Type::Signal_Chest: return "signal_chest";
        case Block_Entity_Type::Chest:          return "chest";
        case Block_Entity_Type::Expedition_Beacon: return "expedition_beacon";
        case Block_Entity_Type::Scribe_Shelf: return "scribe_shelf";
        case Block_Entity_Type::Lectern: return "lectern";
        case Block_Entity_Type::Record_Player: return "record_player";
        case Block_Entity_Type::Rift_Coffer: return "rift_coffer";
        case Block_Entity_Type::Crafting_Table: return "crafting_table";
        case Block_Entity_Type::Enchanting_Table: return "enchanting_table";
        case Block_Entity_Type::Anvil: return "anvil";
        case Block_Entity_Type::Infusion_Station: return "infusion_station";
        case Block_Entity_Type::Furnace:        return "furnace";
        case Block_Entity_Type::Anchor_Vault: // not serialized by Block_Entity_Store
        case Block_Entity_Type::Pack_Donkey:
        case Block_Entity_Type::Pack_Llama:
        case Block_Entity_Type::None:            return "none";
    }
    return "none";
}

Block_Entity_Type block_entity_type_from_name(const std::string& name) {
    if (name == "mob_spawner") return Block_Entity_Type::Mob_Spawner;
    if (name == "copper_dispenser") return Block_Entity_Type::Copper_Dispenser;
    if (name == "copper_dropper") return Block_Entity_Type::Copper_Dropper;
    if (name == "copper_assembler") return Block_Entity_Type::Copper_Assembler;
    if (name == "hopper") return Block_Entity_Type::Hopper;
    if (name == "signal_chest") return Block_Entity_Type::Signal_Chest;
    if (name == "chest") return Block_Entity_Type::Chest;
    if (name == "expedition_beacon") return Block_Entity_Type::Expedition_Beacon;
    if (name == "scribe_shelf") return Block_Entity_Type::Scribe_Shelf;
    if (name == "lectern") return Block_Entity_Type::Lectern;
    if (name == "record_player") return Block_Entity_Type::Record_Player;
    if (name == "rift_coffer") return Block_Entity_Type::Rift_Coffer;
    if (name == "crafting_table") return Block_Entity_Type::Crafting_Table;
    if (name == "enchanting_table") return Block_Entity_Type::Enchanting_Table;
    if (name == "anvil") return Block_Entity_Type::Anvil;
    if (name == "infusion_station") return Block_Entity_Type::Infusion_Station;
    if (name == "furnace") return Block_Entity_Type::Furnace;
    return Block_Entity_Type::None;
}
