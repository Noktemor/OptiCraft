#ifndef OPTICRAFT_WORLD_FILE_H
#define OPTICRAFT_WORLD_FILE_H

#include "utils/configs/Config_World.h"
#include <cstdint>
#include <filesystem>
#include <string>

#include "world/chunks/Chunk.h"
#include "world/storage/Region_File.h"
#include "mobs/Storm_Raid_State.h"
#include "world/storage/Bed_Respawn_Save.h"
#include "entities/player/Player_Vitals.h"
#include "core/game/World_Game_Rules.h"
#include "core/game/Difficulty_Rules.h"
#include "core/game/Hardcore_Rules.h"
#include "core/game/Weather_State.h"

struct World_Settings {
    World_Game_Rules::State game_rules{};
    Hardcore_Rules::State hardcore=Hardcore_Rules::State::Normal;
    Hardcore_Rules::Tier hardcore_tier=Hardcore_Rules::Tier::Classic;
    std::optional<int> difficulty; // absent legacy world uses user default once
    std::optional<Weather_Save::State> weather_state;
    std::string name{"Default World"};
    std::string generation_folder{"Classic"};
    std::uint32_t seed{Config::seed};
    std::uint32_t generation_algorithm{1}; // 1=legacy OpenSimplex2S; 2=fixed value noise; 3=quality-preserving OpenSimplex2S with FP32 GPU/CPU audit; 4=shared FP32 OpenSimplex2S; 5=Ridge CPU; 6=Ridge with layered ores; 7=Ridge with interpolated terrain lattice; 8=coarse watershed; 9=addressed network caves
    std::uint32_t hydrology_revision{1}; // 1 = original watershed, 2 = compact 4-block lattice
    std::string dimension{"overworld"};  // имя из Dimension.h (get_dimension_info)
    std::string biome{"Plains"};         // имя биома (biome_name), для измерения single_biome*
    std::string game_mode{"creative"};   // "creative" | "survival"
    std::string last_played;             // "YYYY-MM-DD HH:MM", для списка миров
    bool has_player_position{false};
    float player_x{0.0f}, player_y{0.0f}, player_z{0.0f};
    uint32_t enchant_seed{0x5A19F37Bu}; // player offer sequence, shared across dimensions
    bool death_return_pending=false; // source death already committed; finish return to Overworld
    std::optional<Bed_Respawn::Anchor> bed_respawn; // local player, per-world and Overworld coordinates
    uint32_t player_burn_v1=0; // optional capped remaining ticks + pulse phase
    uint32_t player_absorption=0; // packed current absorption buffer, not a fresh effect
    std::uint32_t celestial_progress=0;
    std::string player_effects; // versioned fixed-tick status snapshot
    std::optional<Player_Vitals::State> player_vitals;
    float day_time{0.0f};                // нормализованное время суток [0,1)
    bool classic_landmarks{false}; // absent in older worlds
    bool stone_borer_nests{false}; // opt-in at creation, never retrofit old worlds
    bool heathwatch_landmarks{false}; // only enabled when creating a new world
    int day_count{0};                    // сколько полных суток прошло (для фаз луны/солнца)
    bool rift_equipment_rewards{false};   // lazy loot upgrade in new worlds, not a terrain flag
    bool rift_shrines{false}; // explicit new-world opt-in; old generators and saves remain pinned
    bool storm_raid_v1{false};
    Storm_Raid_State::State storm_raid{};
    bool bird_raids_v1{false}; // independent rare encounter, never a terrain switch
    int bird_raid_last_day{-1};
    bool web_riders_v1{false}; // independent encounter opt-in; not a voxel-generation flag
    int web_rider_last_day{-1}; // no repeat admission upon reopening the same night
    bool cold_families_v1{false}; // new-world encounter opt-in; never changes generated blocks
    bool rift_well_rooms{false}; // independent opt-in; Stage123 wells keep their original geometry
    bool ocean_salvage_halls{false}; // fresh V9 Overworld only; no retrofit
    bool bastion_foundry{false}; // fresh V9 Overworld/Nether creation; no retrofit
    bool village_night_watch{false}; // fresh normal V9 Overworlds only
    bool marsh_hut_residents{false}; // strictly opt-in for fresh V9 Overworlds
    bool rift_pass_routes{false}; // fresh V9 primary worlds; no retrofit
    bool jungle_shrine_puzzles{false}; // existing shrine plan, opt-in puzzle overlay only
    bool snow_refuges{false}; // explicit new-world opt-in for selected snow shelter cellars
    bool desert_cisterns{false}; // explicit new-world opt-in for rare dry cisterns
    bool mine_broods{false}; // explicit new-world opt-in; no terrain retrofit
};

class World_File {
public:
    explicit World_File(std::filesystem::path path = "worlds/default/world.json");

    bool load(World_Settings& settings) const;
    bool save(const World_Settings& settings) const;

    const std::filesystem::path& get_path() const { return m_path; }

    // Постоянное хранилище чанков: ВСЕ чанки одного пресета лежат в одном
    // region-файле (см. Region_File). Раньше на каждый чанк создавался отдельный
    // c_x_y_z.bin, и при радиусе загрузки 5 это были тысячи файлов по 32 КБ.
    std::filesystem::path get_region_path(const std::string& generation_folder) const;
    // Единая точка доступа для CPU/GPU и фонового I/O; учитывает старые имена.
    std::shared_ptr<Region_File> open_region(const std::string& generation_folder) const;
    // Миграция всех трёх основных измерений при открытии мира, даже не посещённых.
    bool prepare_dimension_regions() const;
    // Путь к сохранению старого формата — нужен только для миграции уже
    // существующих миров, новые файлы в этом формате не создаются.
    std::filesystem::path get_legacy_chunk_path(int chunk_x, int chunk_y, int chunk_z,
                                                const std::string& generation_folder) const;
    bool load_chunk(int chunk_x, int chunk_y, int chunk_z,
                    const std::string& generation_folder,
                    Chunk_Block_Grid& blocks) const;
    bool save_chunk(int chunk_x, int chunk_y, int chunk_z,
                    const std::string& generation_folder,
                    const Chunk_Block_Grid& blocks) const;
    // Сбрасывает индекс region-файла на диск. Звать при выгрузке мира и выходе.
    bool flush_chunks(const std::string& generation_folder) const;
    bool checkpoint(const std::function<bool()>& copy) const;
    bool capture_checkpoint(const std::function<bool(Checkpoint_Region_Sources)>& capture,bool* busy=nullptr) const;

private:
    std::filesystem::path m_path;
};

#endif // OPTICRAFT_WORLD_FILE_H
