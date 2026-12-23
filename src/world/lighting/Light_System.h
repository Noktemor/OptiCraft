#pragma once
#include "world/lighting/Arrival_Source_Masks.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Resident_Sky_Edit_Queue.h"
#include "world/lighting/Light_Row_Frontier.h"
#include "world/lighting/Light_Work_State.h"
#include "world/lighting/Light_Local_Readiness.h"
#include "world/lighting/Light_Save_Certificate.h"
#include "world/lighting/Light_Roof_History.h"
#include "world/lighting/Cooperative_Local_Block_Light.h"
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#include "world/chunks/Sliced_Sky_Columns.h"
#include "world/blocks/Torch_Flame.h"
#include "math/Hash_Utils.h"
#include <chrono>
#include <deque>
#include <list>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
class Chunk_Manager;
class World_Generator;
class Chunk_IO;
class Region_File;

// Resident lighting belongs to the simulation owner. Generation-only initialization
// touches exclusively worker-owned chunks; no resident state is accessed by workers.
class Light_System {
    Chunk_Manager& owner;
    void install_saved_roofs(Chunk&);
    bool sample_saved_optics(std::span<const Resolved_Sky_Proof::Position> keys,
                             std::span<Resolved_Sky_Proof::Digest> out);
    std::optional<Resolved_Sky_Proof::Digest> current_sky_proof(const Chunk&,bool,
        const Resolved_Sky_Proof::Stamp* expected=nullptr);
    // At most one expensive halo capture may be outstanding per world.
    // Other saves still carry their own compact target light and never wait.
    mutable std::weak_ptr<const Light_Save_Certificate::Halo> m_save_halo;
    using Checkpoint_Clock=std::chrono::steady_clock;
    struct Checkpoint_Request {
        glm::ivec3 key;
        Checkpoint_Clock::time_point ready;
        uint8_t attempts=0;
    };
    struct Checkpoint_In_Flight {
        glm::ivec3 key;
        uint8_t required;
        Light_Save_Certificate::Receipt_Ptr receipt;
        uint8_t attempts=0;
        uint64_t instance=0,blocks=0,dirty=0;
    };
    std::optional<Checkpoint_In_Flight> m_light_checkpoint_inflight;
    std::list<Checkpoint_Request> m_light_checkpoint_queue;
    std::unordered_map<glm::ivec3,std::list<Checkpoint_Request>::iterator,Chunk_Key_Hash> m_light_checkpoint_pending;
    void queue_light_checkpoint(glm::ivec3 position,Checkpoint_Clock::time_point ready,uint8_t attempts=0) noexcept;
    std::unordered_set<uint64_t> m_columns_pending_sky_recompute;
    Sliced_Sky_Columns m_sky_column_slices;
    // A changed incoming face only needs a single layer, not another height
    // reduction and pass through the entire neighbouring column.
    std::unordered_set<glm::ivec3,Chunk_Key_Hash> m_pending_sky_seams;
    void advance_sky_seams(size_t limit, std::chrono::steady_clock::time_point deadline);
    struct Sunlight_Height_Column {
        // Абсолютный Y верхнего блока, непрозрачного для солнечного света; world_min_y-1 = пусто.
        std::array<int16_t, Config::chunk_size * Config::chunk_size> top{};
        // Высоты рельефа из генератора — они не меняются, поэтому считаются один раз на колонку. Раньше каждый
        // пересчёт колонки (а он идёт после прихода каждого её чанка) заново делал 1024 вызова get_height.
        std::array<int16_t, Config::chunk_size * Config::chunk_size> generated{};
        bool generated_valid = false;
        bool top_valid = false;
        Light_Roof_History evicted_roofs;
    };
    // Кэш 2D heightmap на каждую загруженную/обновлявшуюся X/Z-колонку. Заполняется из
    // локальных карт высот чанков + базовой высоты генератора, а не повторным проходом по Y.
    std::unordered_map<uint64_t, Sunlight_Height_Column> m_sunlight_heightmap;
    using Pending_Sky_Edit = Resident_Sky_Edit_Queue::Edit;
    // Дедуплицированные X/Z-колонки правок: если игрок быстро ломает несколько блоков
    // в одной вертикальной колонке, свет пересчитывается один раз по итоговому состоянию.
    Resident_Sky_Edit_Queue m_pending_sky_edits;
    int m_frames_since_sky_recompute = 0;
    // Сколько кадров подряд колонку света неба откладывали, потому что приём чанков уже занял время кадра.
    int m_sky_defer_frames = 0;
    std::unordered_map<glm::ivec3, std::vector<uint16_t>, Chunk_Key_Hash> m_light_sources, m_torch_sources;
    // Чанки, пришедшие с пустой сеткой блочного света: свет соседей и их собственных источников
    // дотягивается до них одним инкрементальным проходом (relight_block_light_new_chunks).
    std::deque<glm::ivec3> m_chunks_pending_block_light;
    // Persist only chunk coordinates between frames; never persist Chunk*.
    Light_Row_Frontier m_block_light_frontier;
    Cooperative_Local_Block_Light m_local_block_light;
    Cooperative_Local_Sky_Light m_local_sky_light;
    struct Block_Light_Seed_Progress {
        glm::ivec3 chunk{0};
        size_t source_cursor = 0;
        unsigned face = 0;
        size_t face_cursor = 0;
        bool sources_done = false;
    };
    std::optional<Block_Light_Seed_Progress> m_block_light_seed_progress;
    std::unordered_map<glm::ivec3, uint8_t, Chunk_Key_Hash> m_fluid_light_regions;
    std::deque<glm::ivec3> m_fluid_light_queue;
    uint16_t m_trace_wave_mask=0;
    bool m_trace_dormant=false;
    uint64_t m_trace_wave_sequence=0;
    Checkpoint_Clock::time_point m_trace_wave_start{};
    void trace_work_state()noexcept;
    Light_Local_Readiness::Pair checkpoint_readiness(glm::ivec3)const noexcept;
public:
    explicit Light_System(Chunk_Manager& manager) : owner(manager) {}
    void clear();
    Light_Save_Certificate::Snapshot_Ptr capture_save_light(const Chunk& chunk,bool include_halo=false) const;
    void note_light_checkpoint(glm::ivec3 position) noexcept;
    void advance_light_checkpoints(std::chrono::steady_clock::time_point start);
    bool checkpoint_before_unload(const Chunk& chunk,bool queued=false) noexcept;
    void prepare_unload(int cx,int cy,int cz,bool column_still_loaded);
    void remember_evicted_roof(int cx,int cy,int cz);
    void discard_evicted_roof(int cx,int cy,int cz);
    void commit_unload(int cx,int cy,int cz,bool column_still_loaded);
    void arrival_invalidate(glm::ivec3 position,bool sky);
    void arrival_column(glm::ivec3 position);
    void arrival_sources(glm::ivec3 position,const Chunk_Block_Grid& blocks,
                         std::span<const Block_ID> unpacked={},const Arrival_Source_Masks::Prepared* prepared=nullptr);
    void block_changed(glm::ivec3 pos,Block_Types old_type,Block_Types type,bool fluid);
    void drain_fluid_edits();
    size_t source_chunk_count() const noexcept {return m_light_sources.size();}
    Light_Work_State work_state()const noexcept{
        Light_Work_State s;
        s.set(Light_Work_State::SkyColumns,!m_columns_pending_sky_recompute.empty());
        s.set(Light_Work_State::SkySlice,m_sky_column_slices.active());
        s.set(Light_Work_State::SkySeams,!m_pending_sky_seams.empty());
        s.set(Light_Work_State::SkyEdits,!m_pending_sky_edits.active_empty());
        s.set(Light_Work_State::SkyDormant,m_pending_sky_edits.has_dormant());
        s.set(Light_Work_State::SkyLocal,!m_local_sky_light.empty());
        s.set(Light_Work_State::BlockArrival,!m_chunks_pending_block_light.empty());
        s.set(Light_Work_State::BlockSeed,m_block_light_seed_progress.has_value());
        s.set(Light_Work_State::BlockFrontier,!m_block_light_frontier.empty());
        s.set(Light_Work_State::BlockLocal,!m_local_block_light.empty());
        s.set(Light_Work_State::FluidRegions,!m_fluid_light_regions.empty());
        s.set(Light_Work_State::FluidQueue,!m_fluid_light_queue.empty());
        return s;
    }
    bool stable_for_cold_compaction()const noexcept{return work_state().stable();}
    size_t pending_sky_columns() const noexcept {return m_columns_pending_sky_recompute.size();}
    bool has_pending_sky_column(uint64_t key) const {return m_columns_pending_sky_recompute.contains(key);}
    bool advance_capture(size_t columns);
    void add_light_source(const glm::ivec3& world_pos,Block_Types type);
    void remove_light_source(const glm::ivec3& world_pos,Block_Types type);
    void queue_local_block_light_edit(int wx,int wy,int wz,int radius=Config::max_light_level);
    void process_local_block_light();
    void process_local_sky_light();
    // Инкрементальный пересчёт для только что загруженных чанков (m_chunks_pending_block_light):
    // свет только прибавляется, очистка не нужна; BFS и источники обрабатываются
    // порциями, с возможностью продолжить после следующего кадра.
    void relight_block_light_new_chunks(size_t max_chunks = 8);
    // Локальный пересчёт света неба после правки: вертикальная тень пересчитывается только для
    // колонки правки, горизонтальное растекание — в кубе вокруг неё (см. реализацию).
    void refresh_sunlight_height_column(int chunk_x, int chunk_z);
    void refresh_sunlight_height_cell(int chunk_x,int chunk_z,int lx,int lz);
    int sunlight_height_at(int world_x, int world_z);
    void queue_sunlight_rebuild(int chunk_x, int chunk_z);
    void queue_sunlight_edit(int world_x, int world_y, int world_z);
    void process_pending_sky_edits(size_t max_jobs = 1);
    void recompute_sky_lighting(const std::unordered_set<uint64_t>& changed_chunk_columns,
                                int only_chunk_y = std::numeric_limits<int>::max(),
                                bool refresh_heightmap = true);
    uint8_t get_light_world(int wx,int wy,int wz) const;
    uint8_t get_packed_light_world(int wx,int wy,int wz) const;
    int get_rift_sensor_sky(glm::ivec3 origin) const;
    void advance(std::chrono::steady_clock::time_point chunk_apply_start);
    static Initial_Sky_Cache::Snapshot make_initial_sky_cache(const Chunk& chunk,const World_Generator& generator);
    static void initialize_worker_light(Chunk& chunk,const World_Generator& generator,bool known_open_sky,
                                        const int* prepared_terrain_heights=nullptr,bool capture_cache=false,bool skip_local=false);
    static void prepare_saved_roofs(Chunk&,const World_Generator&,const std::shared_ptr<Region_File>&);
    static void initialize_disk_worker_light(Chunk& chunk,const World_Generator& generator,
        Chunk_IO& io,const std::shared_ptr<Region_File>& region,
        Initial_Sky_Cache::Snapshot resolved,Initial_Sky_Cache::Snapshot sky={});
    // Owner only, while the target is still unpublished.
    bool finish_arrival(Chunk& chunk,glm::ivec3 key);
    bool adopt_resolved_arrival(Chunk& chunk);
    bool adopt_resolved_sky_arrival(Chunk& chunk);
    std::optional<Resolved_Sky_Proof::Digest> live_sky_dependency(const Chunk& center, Resolved_Sky_Proof::Position p, bool column_only=false);
    bool keep_resolved_sky_for_direct_pass(Chunk& chunk);
    static void init_chunk_sky_light(Chunk& chunk, const World_Generator& generator, bool known_open_sky,
        const int* prepared_terrain_heights=nullptr);
    struct Visual_Block_Light { std::array<float,4> center_radius{}; std::array<float,4> color_intensity{}; };
    std::vector<Visual_Block_Light> collect_visual_block_lights(const glm::vec3& eye,size_t max_lights) const;
    std::vector<Torch_Flame::Emitter> collect_torch_flames(glm::vec3 eye) const;
};
