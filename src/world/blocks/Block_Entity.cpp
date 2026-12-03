#include "world/blocks/Block_Entity.h"
#include "world/blocks/Block_Types.h"

Block_Entity_Type block_entity_type_for(Block_Types type) {
    switch (type) {
        case Block_Types::Copper_Dispenser: return Block_Entity_Type::Copper_Dispenser;
        case Block_Types::Copper_Dropper: return Block_Entity_Type::Copper_Dropper;
        case Block_Types::Hopper: return Block_Entity_Type::Hopper;
        case Block_Types::Chest:          return Block_Entity_Type::Chest;
        case Block_Types::Crafting_Table: return Block_Entity_Type::Crafting_Table;
        case Block_Types::Enchanting_Table_I: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_II: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_III: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Enchanting_Table_IV: return Block_Entity_Type::Enchanting_Table;
        case Block_Types::Anvil: return Block_Entity_Type::Anvil;
        case Block_Types::Alchemy_Station: return Block_Entity_Type::Infusion_Station;
        case Block_Types::Furnace:        return Block_Entity_Type::Furnace;
        default:                          return Block_Entity_Type::None;
    }
}

const char* block_entity_type_name(Block_Entity_Type type) {
    switch (type) {
        case Block_Entity_Type::Copper_Dispenser: return "copper_dispenser";
        case Block_Entity_Type::Copper_Dropper: return "copper_dropper";
        case Block_Entity_Type::Hopper: return "hopper";
        case Block_Entity_Type::Chest:          return "chest";
        case Block_Entity_Type::Crafting_Table: return "crafting_table";
        case Block_Entity_Type::Enchanting_Table: return "enchanting_table";
        case Block_Entity_Type::Anvil: return "anvil";
        case Block_Entity_Type::Infusion_Station: return "infusion_station";
        case Block_Entity_Type::Furnace:        return "furnace";
        case Block_Entity_Type::None:            return "none";
    }
    return "none";
}

Block_Entity_Type block_entity_type_from_name(const std::string& name) {
    if (name == "copper_dispenser") return Block_Entity_Type::Copper_Dispenser;
    if (name == "copper_dropper") return Block_Entity_Type::Copper_Dropper;
    if (name == "hopper") return Block_Entity_Type::Hopper;
    if (name == "chest") return Block_Entity_Type::Chest;
    if (name == "crafting_table") return Block_Entity_Type::Crafting_Table;
    if (name == "enchanting_table") return Block_Entity_Type::Enchanting_Table;
    if (name == "anvil") return Block_Entity_Type::Anvil;
    if (name == "infusion_station") return Block_Entity_Type::Infusion_Station;
    if (name == "furnace") return Block_Entity_Type::Furnace;
    return Block_Entity_Type::None;
}
