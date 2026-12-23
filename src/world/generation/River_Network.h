#ifndef OPTICRAFT_RIVER_NETWORK_H
#define OPTICRAFT_RIVER_NETWORK_H

// Реки и озёра по гидрологии рельефа (вместо шумовых русел).
//
//  * Вода стекает по склону: каждая колонка окна стекает в самого низкого соседа (после сглаживания
//    рельефа); низины заполняются до уровня перелива (priority-flood), поэтому тупиков нет.
//  * Водосбор — число колонок, стекающих через клетку. Где он >= kRiverArea, есть река; где >= kWideArea —
//    она шире. Притоки сливаются, потому что стекание детерминировано по рельефу.
//  * Уровень воды реки чуть ниже рельефа (H - 1), поэтому русло идёт по склону и не режет горы глубоко.
//    Исключение — водопады (уровень резко падает), там русло глубже.
//  * Низина, куда стекает река с водосбором >= kRiverArea, — озеро. Его уровень растёт логарифмически с
//    притоком, но не выше перелива низины. Озеро может стоять выше рельефа (см. Column::lake).
//  * Река доходит до уровня моря или до озера: в её нижней точке она соединяется с океаном или озером.
//
// Ограничение: сток считается в окне региона (регион + kMargin с каждой стороны). Притоки дальше
// kMargin от региона не учитываются, поэтому у границ регионов изредка появляются короткие ручьи без стока.

#include "world/generation/Region_Cache.h"
#include "world/generation/Gpu_River_Data.h"
#include <optional>
#include <span>

#include <cstdint>
#include <array>
#include <functional>
#include <memory>

enum class River_Kind : uint8_t {
    None,    // не река
    Air,     // вырезано русло над водой
    Water    // вода
};

class River_Network {
public:
    // Y верхнего твёрдого блока в колонке (x, z).
    using Height_Fn = std::function<int(int world_x, int world_z)>;

    static constexpr int kRegion = 256;   // сторона региона, колонок
    static constexpr int kMargin = 256;   // запас окна вокруг региона
    static constexpr int kNoFall = INT32_MIN;

    struct Column {
        bool river = false;
        int top = 0;            // H: верхний блок рельефа
        int water = 0;          // W: уровень воды
        int bed = 0;            // дно русла (вода выше этого Y)
        int fall = kNoFall;     // нижний уровень водопада в этой колонке, если есть
        bool lake = false;      // колонка озера (вода может стоять выше рельефа)
    };

    River_Network(uint32_t seed, Height_Fn height, int sea_level);
    ~River_Network();
    // Optional identical batched terrain heights, configured before workers start.
    using Height_Row=std::function<bool(int x,int z,int stride,std::span<double>)>;
    using Height_Int_Row=std::function<bool(int x,int z,int stride,std::span<int32_t>)>;
    void set_height_int_rows(Height_Int_Row rows){m_height_int_rows=std::move(rows);}
    using Height_Int_Rect=std::function<bool(int x,int z,int stride,int width,int height,std::span<int32_t>)>;
    void set_height_int_rect(Height_Int_Rect rect){m_height_int_rect=std::move(rect);}


    void set_height_rows(Height_Row rows,bool identical_integer=false){
        m_height_rows=std::move(rows);m_height_rows_integral=identical_integer;
    }
    void set_height_columns(Height_Row columns,bool identical_integer=false){
        m_height_columns=std::move(columns);m_height_columns_integral=identical_integer;
    }

    River_Network(const River_Network&) = delete;
    River_Network& operator=(const River_Network&) = delete;

    Column column_at(int world_x, int world_z) const;
    // Профили чанка в порядке z,x; один неизменяемый снимок региона на чанк.
    void copy_chunk_columns(int chunk_x,int chunk_z,std::span<Column,32*32> out) const;
    std::optional<Column> try_column_at(int world_x,int world_z) const;
    River_Kind kind_at(int world_x, int world_y, int world_z) const;
    void clear_cache() const;
    void trace_cache_usage() const;
    size_t release_unused_regions() const { return m_regions.release_unused_ready()+m_lattice_anchors.release_unused_ready(); }
    void use_fp32_contract(bool enabled);
    void use_lattice_hydrology(bool enabled);
    // Set before generation starts; a different watershed revision may not reuse regional data.
    void use_compact_watershed(bool enabled);
    // Before workers start: candidate normalized ground range. Actual
    // sampled extrema must still fit before the compact data is consumed.
    void set_integer_height_bounds(int low,int high) noexcept {
        m_integer_height_bounds=low<=high&&int64_t(high)-low<=65535?std::optional(std::pair{low,high}):std::nullopt;
    }
    // Async chunk scheduling API: probe without waiting, then warm on a preparation worker.
    bool region_ready_at(int world_x, int world_z) const;
    // Optional forecast-only query: no wait, no build, no LRU promotion.
    bool region_missing_for_height_prefetch(int rx,int rz) const;
    // A positive observation only; contention is not readiness.
    bool region_ready_for_forecast(int rx,int rz) const;
    void prewarm_region_at(int world_x, int world_z) const;

    // Diagnostic worker-only export; does not modify the live region cache.
    bool export_gpu_river_packet(int rx,int rz,Gpu_River_Dispatch::Packet& out) const;

    // Worker-only cold fetch, or nonblocking ready-only fetch. Both retain the
    // same immutable cached region (and its GPU packet) without copying arrays.
    std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> gpu_compact_region(int rx,int rz) const;
    std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> try_gpu_compact_region(int rx,int rz) const;

    // Retain only ready, deterministic integer anchor tiles from this generator.
    struct Anchor_Tile {std::array<int32_t,64*16> h{};};
    struct Anchor_Proof {
        int x=0,z=0;
        std::array<std::shared_ptr<const Anchor_Tile>,4*13> tiles{};
        // A segment never crosses its anchor tile, including for missing tiles.
        size_t segment(int wx,int wz,std::span<double> out,bool& copied) const noexcept;
    };
    Anchor_Proof ridge_anchor_proof(int x,int z) const;

    struct Region;

private:
    std::shared_ptr<const Region> fetch_region(int rx, int rz) const;
    std::shared_ptr<Region> build_region(int rx, int rz, Gpu_River_Dispatch::Packet* capture = nullptr) const;

    std::shared_ptr<Region> build_lattice_region(int rx,int rz) const;
    template<bool Packed,bool IntegerGround,bool Normalized=false,int Margin=kMargin> std::shared_ptr<Region> build_lattice_region_impl(int rx,int rz) const;
    bool m_fp32=false;
    bool m_lattice_hydrology=false;
    bool m_compact_watershed=false;
    uint32_t m_seed;
    int m_sea_level;
    Height_Fn m_height;
    Height_Row m_height_rows,m_height_columns;
    Height_Int_Row m_height_int_rows;
    Height_Int_Rect m_height_int_rect;
    bool m_height_rows_integral=false,m_height_columns_integral=false;
    std::optional<std::pair<int,int>> m_integer_height_bounds;
    void* m_env = nullptr;     // OpenSimplexEnv*
    void* m_grad = nullptr;    // OpenSimplexGradients*

    uint64_t m_id;             // уникальный id экземпляра для thread_local кэша
    mutable Region_Cache<Region> m_regions;   // LRU без замка на построение
    mutable Region_Cache<Anchor_Tile> m_lattice_anchors;

};

#endif // OPTICRAFT_RIVER_NETWORK_H
