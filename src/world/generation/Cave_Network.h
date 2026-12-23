#ifndef OPTICRAFT_CAVE_NETWORK_H
#define OPTICRAFT_CAVE_NETWORK_H

// Пещеры на путях ("червях") в мировых координатах.
//
//  * Сеть путей живёт от Y = -62 до поверхности. Черви спавнятся в мировых ячейках, у каждого
//    свой seed, симуляция идёт в мировых координатах. Поэтому результат для любой точки мира
//    не зависит ни от порядка загрузки чанков, ни от того, какой регион посчитан первым.
//  * Шахты (часть червей) начинаются у реального верхнего блока рельефа и могут его срезать:
//    так появляются входы с поверхности и в воду (вода — там, где ход касается воды ниже уровня
//    моря).
//  * На глубине -150..-63 есть отдельные камеры и редкие огромные комплексы; у
//    последних есть короткий соединительный переход через границу -63/-62 к сети.
//    Небольшие камеры могут быть затоплены, мегакомплексы остаются сухими.
//
// Данные считаются регионами (256x256 колонок) и кэшируются. Регион сам подтягивает червей из
// ячеек с запасом kMargin, поэтому регионы стыкуются без буферов. Потокобезопасно: один общий
// мьютекс на построение и поиск регионов, дополнительно thread_local кэш последнего региона.

#include "world/generation/Region_Cache.h"
#include "world/generation/Gpu_Cave_Data.h"
#include "world/generation/Gpu_Worldgen_Data.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

enum class Cave_Kind : uint8_t {
    None,            // камень / пещеры нет
    Air,             // сеть путей: воздух
    Water,           // сеть путей, касается воды ниже уровня моря
    Sealed_Dry,      // закрытая большая пещера, сухая
    Sealed_Flooded   // закрытая большая пещера, затопленная (выше -120)
};

static_assert(static_cast<uint8_t>(Cave_Kind::None)==0 && static_cast<uint8_t>(Cave_Kind::Air)==1 &&
              static_cast<uint8_t>(Cave_Kind::Water)==2 && static_cast<uint8_t>(Cave_Kind::Sealed_Dry)==3 &&
              static_cast<uint8_t>(Cave_Kind::Sealed_Flooded)==4);

class Cave_Network {
public:
    // Y верхнего твёрдого блока в колонке (x, z) в мировых координатах.
    using Height_Fn = std::function<int(int world_x, int world_z)>;

    static constexpr int kNetworkMinY = -62;   // сеть не опускается ниже
    static constexpr int kNetworkMaxY = 130;   // потолок сети (выше рельефа не бывает)
    static constexpr int kSealedMinY = -150;   // нижняя граница закрытых пещер
    static constexpr int kSealedMaxY = -63;    // верхняя граница: два блока камня до сети
    static constexpr int kFloodFloorY = -120;  // ниже этого закрытые пещеры всегда сухие

    Cave_Network(uint32_t seed, Height_Fn height, int sea_level);
    ~Cave_Network();

    Cave_Network(const Cave_Network&) = delete;
    Cave_Network& operator=(const Cave_Network&) = delete;

    // Тип вокселя в мировых координатах. Для Air/Water поверхность не нужна: вход уже вырезан.
    Cave_Kind kind_at(int world_x, int world_y, int world_z) const;
    // The caller has already resolved this column's exact terrain-top Y.
    Cave_Kind kind_at_terrain_top(int world_x,int terrain_y,int world_z) const;

    // Батч-запрос для вертикального столбца: регион ищется один раз, а не на каждый воксель.
    // Результат i записывается в out[i * y_stride]; это позволяет сразу писать в layout y,z,x.
    // A full 32^3 aligned section. Output must be zero-initialized.
    void stamp_chunk_kinds(int chunk_x,int chunk_z,int first_y,Cave_Kind* out) const;
    // Для материала важны только вырезание и вода. Раздельные сетевые и
    // закрытые пещеры остаются в региональном хранилище без изменений.
    struct Material_Row { uint32_t carved=0, wet=0; };
    void stamp_material_rows(int chunk_x,int chunk_z,int first_y,Material_Row* rows) const;
    void stamp_material_rows_slice(int chunk_x,int chunk_z,int first_y,Material_Row* rows) const;
    void fill_column_kinds(int world_x, int world_z, int first_y, int count,
                           Cave_Kind* out, size_t y_stride = 1) const;

    // Для тестов и инструментов: сбросить кэш регионов (результат не меняется).
    void clear_cache() const;
    void trace_cache_usage() const;
    size_t release_unused_regions() const { return m_regions.release_unused_ready() + m_gpu_stamps.release_unused_ready() +
               m_fp32_tiles.release_unused_ready() + m_fp32_stamps.release_unused_ready() + m_fp32_halo.release_unused_ready(); }
    void use_fp32_contract(bool enabled,bool ridge=false,uint32_t terrain_revision=0);
    bool export_gpu_noise_tables(Gpu_Noise_Tables&) const;
    bool export_gpu_tables(Gpu_Cave_Dispatch::Tables& out) const;
    // Async chunk scheduling API: probe without waiting, then warm on a preparation worker.
    bool region_ready_at(int world_x, int world_z) const;
    // Empty means the required region is not cached and ready; never builds or waits.
    std::optional<Cave_Kind> try_kind_at(int world_x, int world_y, int world_z) const;
    void prewarm_region_at(int world_x, int world_z) const;

    // Emits original primitives for one horizontal chunk, without carving CPU bitmaps.
    bool export_gpu_cave_packet(int chunk_x,int chunk_z,Gpu_Cave_Dispatch::Packet& out) const;

    // Worker-only: may build immutable primitive bins, not CPU masks.
    bool export_gpu_cave_batch(std::span<const Gpu_Cave_Dispatch::Coord> coords,Gpu_Cave_Dispatch::Batch& out) const;
    bool gpu_stamp_region_ready_at(int world_x,int world_z) const;
    struct Region;

private:
    struct Fp32_Tile;
    struct Fp32_Bins;
    struct Fp32_Halo;
    bool lazy_tiles() const noexcept {return m_fp32 && m_terrain_revision>=7;}
    std::shared_ptr<const Fp32_Bins> fp32_bins(int rx,int rz) const;
    std::shared_ptr<const Fp32_Tile> fp32_tile(int chunk_x,int chunk_z,bool ready_only=false,bool point_query=false) const;
    uint32_t m_terrain_revision=0;
    bool m_fp32=false;
    bool m_ridge=false;
    void build_fp32_region(Region&) const;
    std::vector<Gpu_Cave_Dispatch::Stamp> addressed_stamps(int chunk_x,int chunk_z) const;
    std::shared_ptr<const Fp32_Halo> addressed_plan(int chunk_x,int chunk_z) const;
    void fill_addressed_column(int x,int z,Cave_Kind* out) const;
    Cave_Kind addressed_kind_at(int x,int y,int z) const;
    void raster_fp32_rows(std::span<const Gpu_Cave_Dispatch::Stamp>,int x0,int z0,int lower,int upper,Material_Row*) const;
    std::shared_ptr<const Region> fetch_region(int rx, int rz) const;

    uint64_t m_id;                 // уникальный id экземпляра для thread_local кэша
    uint32_t m_seed;
    int m_sea_level;
    Height_Fn m_height;

    // Шум: собственный OpenSimplex2S, как и у World_Generator (та же библиотека, свой seed).
    void* m_env = nullptr;         // OpenSimplexEnv*
    void* m_grad = nullptr;        // OpenSimplexGradients*

    std::shared_ptr<const Gpu_Cave_Dispatch::RegionStamps> fetch_gpu_stamps(int rx,int rz) const;

    mutable Region_Cache<Gpu_Cave_Dispatch::RegionStamps> m_gpu_stamps;
    mutable Region_Cache<Region> m_regions;   // LRU без замка на построение
    mutable Region_Cache<Fp32_Tile> m_fp32_tiles;
    mutable Region_Cache<Fp32_Bins> m_fp32_stamps;
    mutable Region_Cache<Fp32_Halo> m_fp32_halo;

};

#endif // OPTICRAFT_CAVE_NETWORK_H
