#ifndef OPTICRAFT_WORLD_FILE_H
#define OPTICRAFT_WORLD_FILE_H

#include "utils/configs/Config_World.h"
#include <cstdint>
#include <filesystem>
#include <string>

#include "world/chunks/Chunk.h"
#include "world/storage/Region_File.h"

struct World_Settings {
    std::string name{"Default World"};
    std::string generation_folder{"Classic"};
    std::uint32_t seed{Config::seed};
    std::uint32_t generation_algorithm{1}; // 1=legacy OpenSimplex2S; 2=fixed value noise; 3=quality-preserving OpenSimplex2S with FP32 GPU/CPU audit; 4=shared FP32 OpenSimplex2S; 5=Ridge CPU; 6=Ridge CPU with layered ores
    std::string dimension{"overworld"};  // имя из Dimension.h (get_dimension_info)
    std::string biome{"Plains"};         // имя биома (biome_name), для измерения single_biome*
    std::string game_mode{"creative"};   // "creative" | "survival"
    std::string last_played;             // "YYYY-MM-DD HH:MM", для списка миров
    bool has_player_position{false};
    float player_x{0.0f}, player_y{0.0f}, player_z{0.0f};
    uint32_t enchant_seed{0x5A19F37Bu}; // player offer sequence, shared across dimensions
    uint32_t player_absorption=0; // packed current absorption buffer, not a fresh effect
    std::uint32_t celestial_progress=0;
    std::string player_effects; // versioned fixed-tick status snapshot
    float day_time{0.0f};                // нормализованное время суток [0,1)
    int day_count{0};                    // сколько полных суток прошло (для фаз луны/солнца)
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
    bool capture_checkpoint(const std::function<bool(Checkpoint_Region_Sources)>& capture) const;

private:
    std::filesystem::path m_path;
};

#endif // OPTICRAFT_WORLD_FILE_H
