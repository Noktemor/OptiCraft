//
// Block_Entity — данные, которые живут "внутри" отдельного блока и не влезают в один
// байт Chunk_Block_Grid: содержимое сундука, сетка верстака, слоты печи. Сам блок
// (Block_Types::Chest/Crafting_Table/Furnace) — это только то, что видно в чанке и
// из чего строится меш; Block_Entity — это состояние ЭТОГО КОНКРЕТНОГО блока в мире,
// как инвентарь сундука в Minecraft.
//
// Хранится не в Chunk (одна запись на редкий "особый" блок, незачем раздувать каждый
// чанк), а плоской картой в Chunk_Manager: world position -> Block_Entity (см.
// Chunk_Manager::m_block_entities). Персистентность — отдельный JSON рядом с world.json
// (см. Block_Entity_Store), а не бинарный формат Region_File: тот жёстко заточен под
// ровно 32 КБ блоков на чанк, и на скорую руку пристёгивать к нему записи переменной
// длины — источник тонких багов в устойчивости к падению процесса, которой Region_File
// как раз старается добиться (см. комментарий в Region_File.h).
//
#ifndef OPTICRAFT_BLOCK_ENTITY_H
#define OPTICRAFT_BLOCK_ENTITY_H

#include <cstdint>
#include <array>
#include <string>
#include <vector>
#include "entities/player/Inventory.h" // Item_Stack — предметы в этой игре это блоки, отдельного реестра предметов нет

enum class Block_Entity_Type : uint8_t {
    None = 0,
    Chest = 1,
    Crafting_Table = 2,
    Furnace = 3,
    Enchanting_Table = 4,
    Infusion_Station = 5, Anvil = 6, Hopper = 7, Copper_Dispenser = 8, Copper_Dropper = 9, Rift_Coffer = 10, Record_Player = 11, Expedition_Beacon = 12, Copper_Assembler = 13, Signal_Chest = 14,
    Lectern = 17, Scribe_Shelf = 18, Mob_Spawner = 19,
    Anchor_Vault = 15, Pack_Donkey = 16, Pack_Llama = 20 // UI-only; never per-cell block entities.
};

inline constexpr bool shared_chest_entity(Block_Entity_Type type) {
    return type==Block_Entity_Type::Chest||type==Block_Entity_Type::Signal_Chest;
}

// Печь: 2 слота, которыми управляет игрок (вход сверху, топливо снизу — как в Minecraft),
// плюс 1 выходной. Жарка идёт в Chunk_Manager::update_block_entities по таблице
// assets/smelting.json (см. Smelting.h), состояние горения лежит в полях ниже.
namespace Block_Entity_Slots {
    constexpr size_t chest = 27;
    constexpr size_t pack_donkey = 15;
    constexpr size_t crafting_table = 9; // сетка 3x3, выход не хранится — считается на лету по Recipe_Registry
    constexpr size_t furnace = 3;
    constexpr size_t infusion = 7;
    constexpr size_t infusion_legacy=0,infusion_reagent=1,infusion_output=2,infusion_fuel=6;
    constexpr std::array<size_t,3> infusion_vessels{3,4,5};
    constexpr size_t enchanting_table = 2; // tool + lapis        // 0 = вход (верх), 1 = топливо (низ), 2 = выход

    constexpr size_t furnace_input = 0;
    constexpr size_t furnace_fuel = 1;
    constexpr size_t furnace_output = 2;
}

struct Block_Entity {
    Block_Entity_Type type = Block_Entity_Type::None;
    std::vector<Item_Stack> slots;
    uint16_t assembler_mask=0;
    bool assembler_disabled(size_t i) const {
        return type==Block_Entity_Type::Copper_Assembler&&i<9&&(assembler_mask&(1u<<i))!=0;
    }

    // Двойной сундук: смещение до "второй половины" в мировых координатах (только X/Z,
    // сундуки не связываются по Y). (0,0) значит "не связан" — валидная ссылка обязана
    // быть ненулевой, потому что связывать сундук сам с собой бессмысленно.
    int8_t paired_dx = 0;
    int8_t paired_dz = 0;
    bool has_pair() const { return paired_dx != 0 || paired_dz != 0; }

    // Печь (секунды): сколько ещё горит текущая порция топлива / на сколько она была рассчитана
    // (для шкалы огня) / сколько уже прожарен предмет во входном слоте. Сохраняются на диск.
    float burn_time_left = 0.0f;
    float burn_time_total = 0.0f;
    float cook_progress = 0.0f;
    // Remaining game ticks until this hopper may transfer again. Snapshot-only
    // representation; during simulation Chunk_Manager maintains absolute deadlines.
    // An absent field in older saves means immediately ready.
    uint8_t hopper_cooldown_ticks = 0;
    int8_t record_playlist_slot = -1; // last slot visited in the chest above
    Block_Types spawner_egg = Block_Types::Air;
    uint16_t spawner_ticks = 0;
    uint16_t record_ticks_left = 0; // тики записи, независимо от аудиоустройства
    // Рецепт, которому принадлежит накопленный прогресс печи.
    Block_Types furnace_input = Block_Types::Air;
    uint32_t furnace_xp_hundredths=0; // earned on committed smelts; independent of output slot
    Block_Types infusion_input = Block_Types::Air, infusion_reagent = Block_Types::Air;
    float brew_progress=0.f;
    std::array<Block_Types,3> brew_inputs{};
    Block_Types brew_reagent=Block_Types::Air;
    uint8_t brew_charges=0;
    bool is_burning() const { return burn_time_left > 0.0f; }

    static Block_Entity make(Block_Entity_Type entity_type) {
        Block_Entity entity;
        entity.type = entity_type;
        switch (entity_type) {
            case Block_Entity_Type::Scribe_Shelf:
                entity.slots.resize(6);
                break;
            case Block_Entity_Type::Lectern:
            case Block_Entity_Type::Record_Player:
                entity.slots.resize(1);
                break;
            case Block_Entity_Type::Copper_Dispenser:
            case Block_Entity_Type::Copper_Dropper:
            case Block_Entity_Type::Copper_Assembler:
                entity.slots.resize(9);
                break;
            case Block_Entity_Type::Hopper:
                entity.slots.resize(5);
                break;
            case Block_Entity_Type::Rift_Coffer:
            case Block_Entity_Type::Chest:
            case Block_Entity_Type::Signal_Chest:
            case Block_Entity_Type::Anchor_Vault:
                entity.slots.assign(Block_Entity_Slots::chest, Item_Stack{});
                break;
            case Block_Entity_Type::Crafting_Table:
                entity.slots.assign(Block_Entity_Slots::crafting_table, Item_Stack{});
                break;
            case Block_Entity_Type::Anvil:
            case Block_Entity_Type::Enchanting_Table:
                entity.slots.assign(Block_Entity_Slots::enchanting_table, Item_Stack{});
                break;
            case Block_Entity_Type::Infusion_Station:
                entity.slots.resize(Block_Entity_Slots::infusion);
                break;
            case Block_Entity_Type::Furnace:
                entity.slots.assign(Block_Entity_Slots::furnace, Item_Stack{});
                break;
            case Block_Entity_Type::Pack_Donkey:
                entity.slots.resize(Block_Entity_Slots::pack_donkey);
                break;
            case Block_Entity_Type::Pack_Llama:
                entity.slots.resize(3);
                break;
            case Block_Entity_Type::Mob_Spawner:
            case Block_Entity_Type::Expedition_Beacon:
            case Block_Entity_Type::None:
                break;
        }
        return entity;
    }
};

// Есть ли у типа блока Block_Entity вообще (используется при постановке/поломке блока,
// см. Chunk_Manager::set_block_world) — единая точка, откуда это спрашивают, чтобы
// добавление нового "блока с начинкой" в будущем не потребовало искать все места вручную.
Block_Entity_Type block_entity_type_for(Block_Types type);

constexpr bool indexed_block_entity(Block_Entity_Type type) noexcept {
    return type==Block_Entity_Type::Furnace||type==Block_Entity_Type::Infusion_Station||
        type==Block_Entity_Type::Expedition_Beacon||type==Block_Entity_Type::Record_Player||type==Block_Entity_Type::Mob_Spawner;
}

const char* block_entity_type_name(Block_Entity_Type type); // "chest"/"crafting_table"/"furnace" — для сериализации
Block_Entity_Type block_entity_type_from_name(const std::string& name);

#endif //OPTICRAFT_BLOCK_ENTITY_H
