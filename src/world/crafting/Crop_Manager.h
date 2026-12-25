//
// Crop_Manager — рост посевов (пшеница, морковь) на грядках.
//
// Стадии роста — это отдельные блоки (Wheat_Crop_0..3, Carrot_Crop_0..3), а сам таймер роста живёт
// здесь: на каждый посаженный росток при посадке случайно выбирается полное время роста
// (Config::crop_grow_seconds_min..max, 3-6 минут). Если рядом с грядкой есть вода (в пределах
// Config::farmland_water_radius блоков), рост идёт в Config::crop_wet_growth_multiplier раза быстрее,
// а сама грядка рисуется «влажной» (Farmland_Wet).
//
// Растут только посевы в ЗАГРУЖЕННЫХ чанках (как в Minecraft). Состояние сохраняется в crops.txt
// рядом с world.json. Дикие морковки из генерации мира (уже спелые) в менеджере не числятся.
//
#ifndef OPTICRAFT_CROP_MANAGER_H
#define OPTICRAFT_CROP_MANAGER_H

#include "utils/configs/Config_Farming.h"
#include "world/crafting/Farming_Rules.h"
#include "world/crafting/Gourd_Rules.h"
#include <functional>
#include <optional>
#include <glm/glm.hpp>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>
#include "world/blocks/Block_Types.h"
#include "math/Hash_Utils.h"
#include "world/crafting/Resident_Plant_Map.h"

class Chunk_Manager;
class Dropped_Item_Manager;

enum class Crop_Kind : uint8_t { Wheat = 0, Carrot = 1, Potato = 2, Pumpkin = 3, Melon = 4, Beetroot = 5, Cocoa = 6, Nether_Wart = 7, Chorus = 8 };

class Crop_Manager {
public:
    Crop_Manager();

    // --- Справочные функции (без состояния) ---
    static bool is_crop_block(Block_Types type);
    static Crop_Kind kind_of(Block_Types crop_block);
    static int stage_of(Block_Types crop_block);
    static std::optional<Crop_Kind> seed_kind(Block_Types item) noexcept;
    static constexpr Block_Types fruit_of(Crop_Kind kind) noexcept {
        return kind==Crop_Kind::Pumpkin?Block_Types::Pumpkin:kind==Crop_Kind::Melon?Block_Types::Melon:Block_Types::Air;
    }
    static constexpr Block_Types stem_seed(Crop_Kind kind) noexcept {
        return kind==Crop_Kind::Pumpkin?Block_Types::Pumpkin_Seeds:kind==Crop_Kind::Melon?Block_Types::Melon_Seeds:Block_Types::Air;
    }              // 0..3
    static Block_Types crop_block(Crop_Kind kind, int stage); // stage 0..3
    static bool is_mature(Block_Types crop_block);
    static bool accepts_player_soil(Crop_Kind kind,Block_Types soil) noexcept {
        if(kind==Crop_Kind::Nether_Wart)return soil==Block_Types::Soul_Sand;
        return kind!=Crop_Kind::Cocoa&&(soil==Block_Types::Farmland||soil==Block_Types::Farmland_Wet);
    }
    static bool is_farmland(Block_Types type);                // любая грядка (сухая/мокрая/дикая)
    // Есть ли блок воды в радиусе Config::farmland_water_radius от грядки (по горизонтали, ±1 по высоте).
    static bool has_water_nearby(const Chunk_Manager& chunk_manager, const glm::ivec3& farmland_pos);

    // Посадить росток в pos (блок в мире ставит вызывающий). Время роста выбирается случайно.
    void plant(const glm::ivec3& pos, Crop_Kind kind);
    // Owner-thread admission: false leaves the grid and plant indices unchanged.
    bool plant_world(const glm::ivec3& pos, Crop_Kind kind, Chunk_Manager& world,bool mature_replant=false);
    // Bounded discovery of naturally growing columns near the simulation body.
    void discover_stack_plants(float dt,Chunk_Manager& world,glm::ivec3 center,float growth_scale=1.f);
    void tick_stack_plants(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale=1.f);
    // Tree edits enqueue small persistent jobs; only the owner tick performs decay.
    void notify_tree_removed(glm::ivec3 pos,Chunk_Manager& world,bool definite);
    void tick_leaf_decay(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed);
    size_t leaf_pending() const {return m_leaf_scans.size()+m_leaf_checks.size();}

    bool plant_reed_world(glm::ivec3 pos,Chunk_Manager& world);
    void register_reed(glm::ivec3 pos);
    void update_reeds(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale=1.f);
    bool plant_cactus_world(glm::ivec3 pos,Chunk_Manager& world);
    void register_cactus(glm::ivec3 pos);
    void update_cacti(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale=1.f);
    size_t cactus_count() const{return m_cacti.size();}
    size_t reed_count() const{return m_reeds.size();}
    bool plant_chorus_world(glm::ivec3 pos,Chunk_Manager& world);
    bool harvest_chorus_world(glm::ivec3 crown,Chunk_Manager& world);
    // On edit: enqueue only; a later resident simulation tick validates ownership.
    void notify_chorus_removed(glm::ivec3 parent);
    bool plant_cocoa_world(glm::ivec3 pos,glm::ivec3 log,Chunk_Manager& world);
    bool till_world(const glm::ivec3& pos, Block_Types farmland, Chunk_Manager& world, bool clear_above);
    // Грядки без ростков тоже гидратируются, высыхают и могут стать землёй.
    void register_farmland(const glm::ivec3& pos, bool initially_wet);
    // Возвращает false при отсутствии грядки или неудачной записи в мир.
    bool trample(const glm::ivec3& pos, Chunk_Manager& world, std::vector<glm::ivec3>& changed);
    // Контейнер с компостом использует уровни 0..8 в метаданных блока.
    enum class Compost_Result { Ignored, Fed, Collected };
    Compost_Result use_composter(const glm::ivec3& pos, Block_Types held, Chunk_Manager& world);
    void remove(const glm::ivec3& pos);
    bool fertilize(const glm::ivec3& pos, Chunk_Manager& chunk_manager);
    bool rabbit_nibble(const glm::ivec3& pos,Chunk_Manager& world);
    void clear() { m_crops.clear(); m_chorus_nodes.clear(); m_soils.clear(); m_composters.clear(); m_reeds.clear(); m_cacti.clear();m_leaf_scans.clear();m_leaf_checks.clear();m_leaf_scan_cursor=m_leaf_check_cursor=0;m_leaf_elapsed=0.f; m_stack_discovery_cursor=0; m_stack_discovery_time=0.f; m_stack_sim_time=0.; }
    size_t size() const { return m_crops.size(); }

    // Двигает рост. В out_changed попадают позиции блоков, которые изменились (для обновления меша).
    void update(float delta_time, Chunk_Manager& chunk_manager, std::vector<glm::ivec3>& out_changed,
                bool raining = false, const std::function<bool(glm::ivec3)>& blocked={},float growth_scale=1.f);

    std::string serialize() const;
    void deserialize(const std::string& text);

private:
    struct Crop {
        Crop_Kind kind = Crop_Kind::Wheat;
        float progress = 0.0f;   // накопленное «время роста», секунды
        float total = 240.0f;    // сколько нужно набрать до спелости
        float fruit_wait=Gourd_Rules::fruit_wait_seconds; // only read for fruiting stems
    };
    struct Soil {
        uint8_t moisture = 0;       // 0..7, промежуточная влажность сохраняется между сессиями
        float check_left = 0.f;
        float dry_age = 0.f;
    };
    Resident_Plant_Map<Crop> m_crops;
    Resident_Plant_Map<float> m_chorus_nodes; // sparse cultivated descendants, seconds until next support check
    Resident_Plant_Map<Soil> m_soils;
    Resident_Plant_Map<float> m_composters;
    Resident_Plant_Map<float> m_reeds; // cultivated cane cells, seconds of top growth
    Resident_Plant_Map<float> m_cacti;
    struct Leaf_Scan {uint16_t cursor=0,stop=0;};
    Resident_Plant_Map<Leaf_Scan> m_leaf_scans;
    Resident_Plant_Map<uint8_t> m_leaf_checks;
    size_t m_leaf_scan_cursor=0,m_leaf_check_cursor=0;
    float m_leaf_elapsed=0.f;
    void enqueue_leaf(glm::ivec3 p,Chunk_Manager& world);

    unsigned m_stack_discovery_cursor=0;
    float m_stack_discovery_time=0.f;
    double m_stack_sim_time=0.;
    bool plant_stack_world(glm::ivec3 pos,Chunk_Manager& world,Block_Types plant,Resident_Plant_Map<float>& cells);
    void update_stack(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,Block_Types plant,Resident_Plant_Map<float>& cells,float growth_scale);
    std::vector<glm::ivec3> m_active_positions;
    std::mt19937 m_rng;
};

#endif //OPTICRAFT_CROP_MANAGER_H
