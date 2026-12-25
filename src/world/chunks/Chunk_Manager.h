#include "world/chunks/Region_Prep_Gate.h"
#include "world/blocks/Torch_Flame.h"
//
// Created by noktemor on 28.03.2026.
//

#ifndef OPTICRAFT_CHUNK_MANAGER_H
#define OPTICRAFT_CHUNK_MANAGER_H

#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <set>
#include <map>
#include <unordered_set>
#include <unordered_map>
#include <chrono>
#include <memory>
#include <limits>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <mutex>
#include <queue>
#include <thread>
#include <optional>
#include <variant>
#include <vector>
#include <glm/glm.hpp>
#include "world/chunks/Chunk.h"
#include "world/chunks/Orgasm_Gpu_Plan.h"
#include "world/chunks/Orgasm_Disk_Queue.h"
#include "world/chunks/Orgasm_Legacy_Index.h"
#include "world/chunks/Orgasm_Deadline_Latency.h"
#include "world/chunks/Orgasm_Request_Budget.h"
#include "world/chunks/Orgasm_Visual_Surface.h"
#include "world/chunks/Orgasm_Far_Horizon.h"
#include "world/chunks/Orgasm_Far_Saved.h"
#include "world/chunks/Orgasm_Retention.h"
#include "world/chunks/Orgasm_Request_Set.h"
#include "world/chunks/Orgasm_Work_Snapshot_Hints.h"
#include "utils/configs/Config_Player.h"
#include "world/lighting/Light_System.h"
#include "world/chunks/Arrival_Liquid_Masks.h"
#include "world/chunks/Orgasm_Exact_Visual.h"
#include "world/chunks/Orgasm_Deferred_Interior.h"
#include "world/lighting/Arrival_Source_Masks.h"
#include "world/chunks/Chunk_Table.h"
#include "world/chunks/Chunk_Retirement_Scan.h"
#include "world/chunks/Chunk_Arrival_Journal.h"
#include "world/chunks/Gpu_Claim_Cancel_Inbox.h"
#include "world/chunks/Gpu_Producer_Inbox.h"
#include "world/chunks/Gpu_Claim_Read_View.h"
#include "world/chunks/Gpu_Claim_Publication_Inbox.h"
#include "world/chunks/Gpu_Promotion_Cancel_Inbox.h"
#include "world/chunks/Gpu_Promotion_Request_Inbox.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#include "world/chunks/Chunk_Slot_Pool.h"
#include "world/chunks/Mesh_Work_Budget.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include "world/chunks/Gpu_World_Window_View.h"
#include "world/storage/Chunk_IO.h"
#include "utils/concurrency/Mpmc_Queue.h"
#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <deque>
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Resident_Tick_Index.h"
#include "math/Hash_Utils.h"
#include "world/generation/World_Generator.h"
#include "world/generation/World_Generator_Binding.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/generation/Legacy_Gpu_Service.h"
#include "world/storage/World_File.h"
#include "world/fluids/Fluid_Simulator.h"
#include "world/logic/Hopper_Schedule.h"

class Texture_Atlas;
class Frustum;
class Gpu_Worldgen;
namespace OptiCraft::Vulkan {class VulkanFrameRuntime;class VulkanMaterialWorldgen;}

struct Renderable_Chunk {
    glm::ivec3 position; // (chunk_x, chunk_y, chunk_z)
    std::shared_ptr<const Chunk_Meshes> meshes;
    uint64_t mesh_version;
    // Секция доступна для GPU-culling: достижима от камеры через прозрачные клетки.
    // Фрустум проверяется уже GPU compute shader в Renderer.
    std::array<bool, Config::chunk_section_count> section_visible{};
    bool flora_skip_render = false;
};

// Single-writer world. Mutations, publication, loading and eviction are owner-thread only.
// The joined Tick physics batch may call const block/chunk/meta lookups concurrently while
// the owner is at the barrier. No publication or chunk destruction during that batch.
// Generation workers publish into protected result queues, not the resident table.
namespace Chunk_Residency { class Surface_Lane; }

class Chunk_Manager {
    friend class Light_System;
    friend class Game; // guarded Vulkan frame borrow; no simulation access
public:
    struct Gpu_Generation_Request {
        glm::ivec3 position;
        Dimension_Id dimension;
        uint64_t claim;
        uint64_t generation;
        std::shared_ptr<Region_File> recovery_region{};
    };
    using Gpu_Generation_Producer=std::function<bool(const Gpu_Generation_Request&)>;
    using Gpu_Producer_Inbox=OptiCraft::Gpu_Producer_Inbox<Gpu_Generation_Producer>;
    using Gpu_Producer_Session=Gpu_Producer_Inbox::Handle;
private:
    using Old_Block=std::pair<Block_Types,uint8_t>;
    std::function<void(glm::ivec3,std::optional<Old_Block>)> m_block_change_listener;
    std::function<void(std::vector<glm::ivec3>,std::vector<glm::ivec3>)> m_attachment_arrival_listener;
    std::function<void(glm::ivec3,Block_Types,uint8_t)> m_copper_arrival_listener;
    void notify_attachment_arrival(const glm::ivec3& position,const Chunk& arriving);
    struct Pair_Edit_Cell {
        glm::ivec3 pos{}, chunk{}, local{};
        Block_Types old_type{}, new_type{};
        uint8_t target_meta=0;
        bool changed=false, sky_changed=false, light_changed=false, save_first=false;
    };
    struct Pair_Edit_Journal {
        // Bounded journal: covers a full 12-block piston load, its destinations,
        // head/base and fragile targets. Furniture still uses two entries.
        std::array<Pair_Edit_Cell,64> cells{};
        unsigned cursor=0;
        size_t count=2;
        bool notify_listener=true;
        // Blasts and large structures can exceed the fixed piston/furniture capacity.
        std::vector<Pair_Edit_Cell> blast_cells;
        const Pair_Edit_Cell& cell(size_t i) const noexcept { return blast_cells.empty()?cells[i]:blast_cells[i]; }
        bool blast() const noexcept { return !blast_cells.empty(); }
    };
    std::optional<Pair_Edit_Journal> m_pair_edit;
    bool resume_pair_edit(size_t max_blast_visits=2048) noexcept;
    bool pair_edit_contains(glm::ivec3 pos) const noexcept;
    bool pair_edit_pins(glm::ivec3 chunk) const noexcept;
    void refresh_chest_visual(glm::ivec3 pos);
    void refresh_chest_visual_neighbors(glm::ivec3 pos);

    struct Chunk_Job {
        glm::ivec3 position;
        uint64_t generation_id;
        // Ниже = обрабатывается раньше. Считается при постановке в очередь.
        int priority;
        Chunk_Residency::Request_Timing timing{};
        Chunk_Residency::Request_Budget::Lease lease{};
        bool visual_priority=false;
        bool surface_sample=false;
    };

    // Работа генерации поставляется по вертикальным колонкам: одна задача может содержать
    // до девяти уровней Y. Это уменьшает очередь/синхронизацию и даёт генератору переиспользовать
    // 2D-поля для всех уровней колонки. Все chunks в задаче имеют одинаковые X/Z.
    struct Chunk_Column_Job {
        int chunk_x = 0;
        int chunk_z = 0;
        uint64_t generation_id = 0;
        int priority = 0;
        std::vector<Chunk_Job> chunks;
        uint8_t region_waiting_parts=0;
    };

    // Persistent prioritized backlog for the current streaming window. Without this
    // cache, every time a few requests completed load_around() rescanned and sorted
    // the entire render-distance square again (41x41 columns at 20 chunks).
    std::vector<Chunk_Residency::Column> m_column_load_backlog;
    Chunk_Residency::Forecast m_stream_forecast{};
    Chunk_Residency::Deadline_Latency m_deadline_latency;
    size_t m_column_load_backlog_cursor = 0;
    // GPU-only requests have their own scan cursor: CPU worker saturation must
    // never prevent the Vulkan producer from filling free owned slots.
    Chunk_Residency::GpuPlan<glm::ivec3> m_gpu_visual_backlog;
    std::unique_ptr<Chunk_Residency::Surface_Lane> m_surface_lane;
    bool m_surface_lane_active=false,m_surface_lane_cpu_mode=false;
    Chunk_Residency::Exact_Visual_Cache m_exact_visual;
    Chunk_Residency::Deferred_Interior m_deferred_interior;
    bool deferred_interior(int x,int y,int z)const noexcept{return m_deferred_interior.size()&&m_deferred_interior.contains(x,y,z);}
    bool try_defer_interior(const glm::ivec3& p);
    void refresh_deferred_interior();
    void reactivate_column(int x,int z,Chunk_Residency::Mask mask)noexcept;
    void reprioritize_unsent_columns()noexcept;
    void advance_deferred_interior();
    void clear_deferred_interior();
    bool exact_visual_background(int x,int y,int z)const noexcept;
    bool exact_visual_far(const glm::ivec3& p)const;
    void refresh_exact_visual();
    void clear_exact_visual();
    std::vector<Chunk_Residency::SurfaceTile> m_surface_preview_tiles;
    std::vector<glm::ivec2> m_surface_parent_refused;
    Chunk_Coord_Set m_surface_verified_columns,m_surface_refined_columns;
    bool try_authorize_surface_column(int x,int z);
    std::shared_ptr<const Chunk_Residency::SurfaceFrame> m_surface_preview_frame;
    std::unique_ptr<Chunk_Residency::Far_Horizon_Lane> m_far_horizon;
    Chunk_Residency::Far_Loading_Mesh_Sink m_far_loading_mesh_sink;
    std::unique_ptr<Chunk_Residency::Far_Saved_Lane> m_far_saved_lane;
    Chunk_Residency::Far_Protected_Holds m_far_fluid_visual_holds;
    size_t m_far_bootstrap_cursor=0;
    int m_far_bootstrap_x=0,m_far_bootstrap_z=0,m_far_bootstrap_radius=0;
    bool m_far_bootstrap_done=false;
    std::chrono::steady_clock::time_point m_far_bootstrap_start{};
    size_t m_surface_preview_cursor=0;
    int m_surface_view_octant=-1;
    uint64_t m_surface_preview_revision=0;
    bool m_surface_preview_dirty=false;
    std::atomic<bool> m_surface_proxy_fade_allowed{true};
    void update_surface_previews();
    void drop_surface_preview(int x,int z)noexcept;
    void drop_empty_surface_preview(int x,int y,int z)noexcept;
    void clear_surface_previews()noexcept;
    uint64_t m_cpu_surface_probe_counter=0;
    size_t m_gpu_visual_cursor = 0;
    // Independent, persistent secondary scan: player movement reprioritizes
    // nearby positions without permanently starving more distant GPU sections.
    size_t m_gpu_visual_fair_cursor = 0;
    uint64_t m_gpu_visual_probe_counter = 0;
    glm::ivec2 m_gpu_visual_center{std::numeric_limits<int>::min(),
                                   std::numeric_limits<int>::min()};
    int m_gpu_visual_center_y = std::numeric_limits<int>::min();
    int m_gpu_visual_radius = -1, m_gpu_visual_cpu_radius = -1;
    int m_gpu_visual_vertical_half = -1;
    uint64_t m_gpu_visual_generation = 0;
    glm::ivec2 m_column_backlog_center{std::numeric_limits<int>::min(),
                                       std::numeric_limits<int>::min()};
    int m_column_backlog_radius = -1;
    int m_column_backlog_vertical_half = -1;
    int m_column_backlog_min_cy = std::numeric_limits<int>::min();
    int m_column_backlog_max_cy = std::numeric_limits<int>::max();
    uint64_t m_column_backlog_generation = 0;

    // После однократной подготовки X/Z-данных уровни колонки распараллеливаются внутри
    // того же пула воркеров. Подготовка immutable и живёт, пока последние уровни не готовы.
    struct Chunk_Build_Job {
        Chunk_Job job{};
        Chunk_Ptr chunk{};
        std::shared_ptr<World_Generator::Prepared_Column> prepared{};
        size_t prepared_index = 0;
        std::vector<uint32_t> overlay_result;
        uint64_t overlay_edits = 0;
        OptiCraft::Vulkan::OverlayReference overlay_reference;
    };
    struct Gpu_Column_Input {
        std::array<Gpu_Material_Column, Config::chunk_size * Config::chunk_size> columns{};
        std::vector<int> ys;
        Gpu_Base_Region region;
        int cx = 0, cz = 0;
        bool vulkan = false;
    };
    struct Gpu_Batch {
        uint64_t generation_id = 0;
        std::shared_ptr<World_Generator::Prepared_Column> prepared;
        std::vector<Chunk_Build_Job> builds;
        std::vector<size_t> gpu_indices; // Y levels accelerated in this dispatch
        bool gpu_base_voxels = false;
        uint64_t gpu_base_ticket = 0;
        OptiCraft::Vulkan::OverlayReference overlay_reference;
        bool dispatched_vulkan = false;
        bool cpu_fallback = false;
        std::unique_ptr<Gpu_Column_Input> input;
        std::unique_ptr<Gpu_Overlay_Work> overlay;
        std::chrono::steady_clock::time_point started{};
    };
    struct Gpu_Validation_Job {
        Gpu_Batch batch;
        std::vector<uint32_t> materials;
        Gpu_Material_Result::Encoding encoding = Gpu_Material_Result::Encoding::Legacy32;
        uint64_t epoch = 0;
    };
    struct Region_Prep_Job {
        int chunk_x = 0;
        int chunk_z = 0;
        uint64_t generation_id = 0;
        int priority = 0;
        int64_t region_key = 0;
        uint8_t parts_mask = 0;
        uint64_t attempt = 0;
        bool speculative=false;
        std::array<std::pair<int,int>,4> samples{};
        uint8_t sample_count=0;
    };
    using Generation_Job = std::variant<Chunk_Column_Job, Chunk_Build_Job>;

    struct Chunk_Result {
        glm::ivec3 position;
        uint64_t generation_id;
        Chunk_Ptr chunk;
        Chunk_Residency::Request_Timing timing{};
        Chunk_Residency::Request_Budget::Lease lease{};
        // Admission route is a latency class, not payload provenance. Disk
        // misses may be generated, and a legacy lookup may actually load.
        bool from_storage=false;
        bool from_procedural_cache=false; // bound to the actual successful disk payload, visual only
        std::unique_ptr<Arrival_Liquid_Masks::Prepared> liquid_masks;
        std::unique_ptr<Arrival_Source_Masks::Prepared> source_masks;
        std::shared_ptr<const OptiCraft::Vulkan::PreparedChunk> visual_image;
    };

    // Границы области захвата (см. begin_capture_region), прикладываются к задаче меша в момент
    // постановки. За пределами области соседние чанки НЕ существуют, а не «неизвестны»: воркер
    // трактует их как воздух, поэтому у границы кадра строятся боковые грани и срез мира
    // получается закрытым, а не пустым внутри.
    struct Capture_Clip {
        bool active = false;
        int min_cx = 0, max_cx = 0, min_cz = 0, max_cz = 0;
    };

    // Задача на асинхронную пересборку меша УЖЕ загруженного, разделяемого чанка (правка
    // блока игроком, или новый сосед подгрузился и старые грани на границе устарели).
    // В отличие от Chunk_Job (генерация нового чанка), тут не передаётся живой Chunk —
    // только самодостаточные снимки блоков, скопированные на главном потоке ДО постановки
    // в очередь (см. enqueue_mesh_rebuild) — так воркер не трогает вообще ничего разделяемого
    // и не гоняется за живыми указателями, которые могли бы стать invalid (выгрузка чанка
    // из другого потока никогда не происходит, но сам Chunk мог бы быть удалён, если бы
    // задача хранила указатель на него, а не позицию + копию данных).
    struct Mesh_Job {
        glm::ivec3 position;
        int priority = 0;
        uint8_t lod_stride = 1;
        Chunk_Block_Grid own_blocks;
        Chunk_Light_Grid own_light;
        // Порядок: -X, +X, -Y, +Y, -Z, +Z. nullopt = сосед не загружен (тот же фолбэк на
        // World_Generator, что и раньше в живом Chunk_Manager::get_block_world).
        Chunk_Block_Faces neighbor_blocks;
        Chunk_Light_Faces neighbor_light;
        // Рёбра и углы за границей (кольцо для AO). ring_valid = false: соседа не было при постановке,
        // клетку отдаст генератор в воркере, как и грани без снимка.
        std::array<Block_ID, Chunk_Ring::kSize> ring_blocks{};
        std::array<bool, Chunk_Ring::kSize> ring_valid{};
        uint64_t generation_id;
        // Счётчик пометок чанка на момент снимка (см. Chunk::get_dirty_epoch): при применении сравнивается.
        uint64_t dirty_epoch = 0;
        // Объект чанка, для которого снят снимок (см. Chunk::get_instance_id). Результат применяется
        // только к нему: на позиции мог появиться другой чанк, пока задача летала в воркере.
        uint64_t instance_id = 0;
        Capture_Clip clip;
        // Срочная пересборка (правка блока игроком): идёт первой в очереди и возвращается по отдельной очереди результатов.
        bool urgent = false;
        uint64_t seq = 0;
        // Световой проход: геометрия не менялась с момента geometry_version, пересобирается только объём света
        // (квады на видеокарте остаются). false — полная задача: новая геометрия и новый geometry_version.
        bool light_only = false;
        uint8_t section_update_mask = static_cast<uint8_t>((1u << Config::chunk_section_count) - 1u);
        uint64_t geometry_version = 0;
    };

    struct Mesh_Result {
        glm::ivec3 position;
        uint64_t generation_id;
        Chunk_Meshes meshes;
        int priority = 0;
        uint64_t dirty_epoch = 0;
        uint64_t instance_id = 0;
        uint64_t seq = 0;
        bool urgent = false;
        bool failed = false; // failure notification, never apply an empty mesh
    };

    // Хранилище загруженных чанков: open-addressing (Robin Hood) вместо chaining hash map —
    // см. подробное обоснование в Chunk_Table.h. get_chunk() вызывается на каждое чтение
    // блока/света и на каждый видимый чанк при рендере каждый кадр, так что устройство ЭТОЙ
    // структуры — самое горячее место во всём Chunk_Manager.
    // Слоты под чанки. Объявлен ДО m_chunks и очереди результатов: уничтожается последним, поэтому
    // делетеры Chunk_Ptr всегда находят живой пул.
    // Declared before chunks/queues: raw Chunk generator links stay valid until their destruction.
    OptiCraft::World_Generator_Binding<World_Generator> m_generator_binding;
    std::unique_ptr<Chunk_Slot_Pool> m_chunk_pool;
    // Буферный слой диска: пачками пишет и читает регионы, не заставляя главный поток ждать диск.
    std::unique_ptr<Chunk_IO> m_chunk_io;
    Chunk_Table m_chunks;
    struct Pending_Work_Snapshot {
        glm::ivec3 position{};
        uint64_t instance=0,epoch=0;
        Chunk_IO::Live_Write_Receipt_Ptr receipt;
    };
    mutable std::array<Pending_Work_Snapshot,16> m_work_snapshots{};
    mutable Chunk_Residency::Work_Snapshot_Hints<> m_work_snapshot_hints;
    size_t m_work_snapshot_cursor=0;
    std::atomic<bool> m_autosave_preparing{false}; // frontend hint, owner decides admission
    std::chrono::steady_clock::time_point m_work_snapshot_next{};
    void collect_work_receipts() noexcept;
    void advance_work_snapshots();
    void clear_work_receipts() noexcept;

    // Меняется при загрузке, выгрузке и замене чанков: по нему кэш обхода достижимости знает, что набор изменился.
    uint64_t m_chunk_set_epoch = 0;
    const uint64_t m_chunk_lookup_identity;
    // Тот же open-addressing, что и у m_chunks, но без нагрузки-значения — только координаты
    // "в полёте": запрошенные к генерации, ожидающие пересборки меша, требующие повторной
    // пересборки. См. Chunk_Coord_Set в Chunk_Table.h.
    // Declared before all queues/results holding leases; workers are joined
    // before destruction. Only the current ticket owns the coordinate marker.
    // Optional bounded capacity census; does not participate in admission
    // until exact allocator ownership across subsystems is established.
    std::unique_ptr<Chunk_Residency::ResidentCensus<>> m_resident_census;
    std::chrono::steady_clock::time_point m_memory_census_next{},m_memory_census_start{};
    size_t m_memory_census_cursor=0,m_memory_census_target=0;
    uint64_t m_memory_census_epoch=0,m_memory_census_dirty=0;
    bool m_memory_census_active=false;
    size_t m_cold_light_cursor=0;
    std::chrono::steady_clock::time_point m_cold_light_next{};
    void advance_cold_light_compaction();
    void advance_memory_census();
    Chunk_Residency::Request_Budget m_request_budget;
    Chunk_Residency::Request_Set m_requested_chunks;
    // Owner-thread only. A reservation is separate from CPU worker requests:
    // stale worker completions cannot erase it. Match the readback concurrency.
    struct Promotion_Reservation { uint64_t ticket=0; glm::ivec3 position{}; uint64_t claim=0; };
    // Long-lived GPU authority, separate from the two in-flight readbacks.
    struct Gpu_Chunk_Claim { uint64_t serial=0; bool bound=false; bool policy=false; bool restore=false; };
    std::unordered_map<glm::ivec3,Gpu_Chunk_Claim,Chunk_Key_Hash> m_gpu_chunk_claims;
    OptiCraft::Gpu_Claim_Cancel_Inbox m_gpu_claim_cancel_inbox;
    OptiCraft::Gpu_Claim_Publication_Inbox m_gpu_claim_publication_inbox;
    std::shared_ptr<OptiCraft::Gpu_Claim_Read_View> m_gpu_claim_read_view =
        std::make_shared<OptiCraft::Gpu_Claim_Read_View>();
    // Claims are only lightweight ownership tokens, not GPU allocations. The
    // old 4096 ceiling could permanently block a 12K+ resident GPU ring;
    // actual allocation remains capped by OwnedWorldRuntime residency budgets.
    static constexpr size_t k_max_gpu_chunk_claims=32768;
    bool cpu_generation_excluded(const glm::ivec3& position) const;
    Gpu_Producer_Inbox m_gpu_producer_inbox;
    Gpu_Producer_Session m_gpu_generation_producer; // world owner only
    int m_gpu_generation_cpu_radius=6;
    std::chrono::steady_clock::time_point m_next_gpu_visual_retry{};
    bool gpu_generation_candidate(const glm::ivec3& position) const;
    void prune_gpu_generation_claims(bool all_pending=false);
    void offer_gpu_generation(const glm::ivec3& position,Gpu_World_Streaming::Budget& budget);
    bool prepare_surface_hints(bool cpu);
    void pump_gpu_visual_streaming();
    std::array<Promotion_Reservation,OptiCraft::Gpu_Promotion_Cancel_Inbox::capacity> m_promotions{};
    OptiCraft::Gpu_Promotion_Cancel_Inbox m_gpu_promotion_cancel_inbox;
    static_assert(OptiCraft::Gpu_Promotion_Request_Inbox::capacity == OptiCraft::Gpu_Promotion_Cancel_Inbox::capacity);
    OptiCraft::Gpu_Promotion_Request_Inbox m_gpu_promotion_request_inbox;
    OptiCraft::Gpu_Promotion_Commit_Inbox m_gpu_promotion_commit_inbox;
    static_assert(OptiCraft::Gpu_Promotion_Commit_Inbox::capacity == OptiCraft::Gpu_Promotion_Cancel_Inbox::capacity);
    bool commit_gpu_chunk_promotion(uint64_t ticket, std::unique_ptr<Chunk> prepared,
                                    const std::function<bool()>& source_current);
    // A wholesale CPU queue reset may leave workers holding old jobs that
    // can still write to disk. Until per-job authority is tracked, reject
    // promotions after such a reset for the rest of this manager's lifetime.
    bool m_promotion_tracking_safe=true;
    bool m_promotion_storage_bound=false;
    OptiCraft::Gpu_Persistence_Region_Inbox<Region_File> m_gpu_persistence_region_inbox;
    std::shared_ptr<Region_File> m_gpu_persistence_region;
    Chunk_Residency::Legacy_Index m_legacy_index;
    bool m_legacy_plan_pending=false;
    static inline std::atomic<uint64_t> s_promotion_ticket{0};
    static uint64_t allocate_promotion_ticket() noexcept;
    bool promotion_reserved(const glm::ivec3& position) const;
    bool promotion_eligible(const glm::ivec3& position, uint64_t bound_claim=0, bool restore=false);
    void cancel_all_gpu_promotions();
    Chunk_Arrival_Journal<glm::ivec3, 9> m_chunk_arrival;
    Chunk_Residency::Request_Timing m_arrival_timing{};
    std::unique_ptr<Arrival_Liquid_Masks::Prepared> m_arrival_liquid_masks;
    std::unique_ptr<Arrival_Source_Masks::Prepared> m_arrival_source_masks;
    Chunk_Residency::Request_Budget::Lease m_arrival_lease;
    // The table reserves authority immediately; the journal gates owner-side visibility.
    bool m_chunk_arrival_deferred = false;
    uint64_t m_gpu_arrival_ticket = 0; // only the world owner; at most one private arrival
    const Chunk* cached_voxel_read_chunk(int cx,int cy,int cz) const;
    bool chunk_visible(int cx,int cy,int cz) const noexcept {
        return m_chunk_arrival.visible({cx,cy,cz});
    }
    bool resume_chunk_arrival() noexcept;
    Chunk_Result m_chunk_arrival_waiting{}; // one CPU result retained if table growth fails
    bool register_arrived_chunk(Chunk_Result& result);
    void apply_chunk_arrival_stage(const glm::ivec3& position, size_t stage);

    Light_System m_light_system{*this};
    unsigned m_cold_melt_cursor=0;
    float m_cold_melt_elapsed=0.f;

    // Горизонтальная позиция игрока в чанках (x, z) — вертикальный столбец загружается
    // целиком (см. Config::world_height_chunks), поэтому раньше здесь Y не хранился. Теперь
    // m_player_chunk_y тоже нужен — не для того, ЧТО грузится (весь столбец грузится
    // по-прежнему), а для того, В КАКОМ ПОРЯДКЕ: чанки рядом с текущей высотой игрока
    // приоритетнее далёкого неба/подземелья (см. Chunk_Job::priority).
    glm::ivec2 m_player_chunk{std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
    int m_player_chunk_y = 0;
    int m_load_radius;

    // Движение игрока: скорость в блоках/с, сглаженная по кадрам. Нужна приоритету загрузки
    // (чанки впереди идут раньше) и выбору вертикального окна.
    glm::vec3 m_player_velocity{0.0f};
    glm::vec3 m_last_player_pos{0.0f};
    std::chrono::steady_clock::time_point m_last_pos_time{};
    std::chrono::steady_clock::time_point m_last_mesh_reprioritize_time{};
    bool m_has_last_pos = false;
    // Полуширина вертикального окна в чанках (оба края включительно). Задаётся
    // настройкой m_vertical_normal (по умолчанию 4 → 9 уровней) и одинакова
    // для ВСЕХ X/Z колонок в квадрате прорисовки, даже во время полёта.
    int m_vertical_normal = 4;
    int m_vertical_half = 4;
    OptiCraft::Gpu_World_Window_View m_gpu_world_window_view;
    // Owner-only hot path; foreign readers use the published copy.
    Gpu_World_Streaming::Window gpu_world_window_owner() const noexcept {
        return {m_player_chunk.x,m_player_chunk_y,m_player_chunk.y,m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};
    }
    // Остались ли в окне незапрошенные чанки (load_around упёрся в лимит очереди). Тогда
    // update_player_position доливает их по мере освобождения очереди.
    bool m_load_backlog = false;

    const World_Generator* m_world_generator = nullptr;
    bool m_rift_equipment_rewards=false; // first-open loot only; never used to generate terrain
    World_File m_world_file;
    std::string m_generation_folder{"Classic"};
    const Texture_Atlas* m_texture_atlas = nullptr;
    uint64_t m_generation_id = 1;
    std::vector<glm::ivec3> m_unloaded_since_last_query;

    std::vector<std::thread> m_workers;
    // Приоритетная очередь вместо FIFO: см. Chunk_Job::priority. Компаратор читает только
    // поле priority, посчитанное заранее при постановке в очередь — сам компаратор
    // не меняется во времени, так что обычный инвариант std::priority_queue не нарушается
    // (в отличие от гипотетического компаратора, читающего живую позицию игрока "на лету").
    // Задачи генерации: приоритетные корзины. Извлечение worker и сброс
    // очередей/счётчиков синхронизированы m_job_mutex; тяжёлая работа вне замка.
    // Regional cache preparation must not be starved behind a continuous mesh queue.
    // It is a small, mutex-protected priority deque and is popped before mesh jobs.
    std::deque<Region_Prep_Job> m_pending_region_prep_jobs;
    std::atomic<bool> m_speculative_region_active{false};
    Chunk_Residency::Region_Probe_Owner m_speculative_region_owner; // under m_job_mutex
    struct Region_Prewarm_Recent {
        int64_t key=0;uint64_t generation=0;std::chrono::steady_clock::time_point next{};uint8_t parts=0;
    };
    std::array<Region_Prewarm_Recent,64> m_prewarm_recent{};
    Priority_Bucket_Queue<Generation_Job> m_pending_jobs;
    std::atomic<size_t> m_pending_job_count{0};
    std::atomic<int> m_sleepers{0};
    void wake_workers();
    // Поколение вида: растёт при каждой смене чанка игрока. Кольца загруженных чанков пересчитываются
    // под него; меш ставится с приоритетом по кольцу, а кольца 0–1 без меша уходят сразу.
    uint32_t m_view_generation = 0;
    // Чанки, чьи секции достижимы от камеры по обходу связности (без GPU frustum-теста).
    // Обновляется get_renderable_chunks на главном потоке и используется как приоритет мешинга.
    mutable Chunk_Coord_Set m_visible_chunks;
    // Плоский список загруженных чанков для обхода кадра: пересобирается только при смене набора
    // (m_chunk_set_epoch), а не каждый кадр обходом хеш-таблицы.
    mutable std::vector<std::pair<glm::ivec3, Chunk*>> m_loaded_cache;
    mutable uint64_t m_loaded_cache_epoch = ~0ull;
    std::vector<Renderable_Chunk> m_vulkan_resident_cache;
    uint64_t m_vulkan_resident_epoch = ~0ull;
    // Скан грязных чанков (rebuild_dirty_chunks) пропускается, пока с прошлого скана, не нашедшего
    // ни одного грязного чанка, никто не стал грязным и набор чанков не менялся.
    bool m_vulkan_primary = false; // main-thread renderer selection
    std::atomic<bool> m_vulkan_primary_worker{false};
    bool m_dirty_scan_clean = false;
    uint64_t m_dirty_scan_events = 0;
    uint64_t m_dirty_scan_set_epoch = 0;
    uint8_t view_ring_of(const glm::ivec3& position) const;
    int mesh_job_priority(const glm::ivec3& position, bool first_mesh,
                          bool lod_transition, bool urgent = false) const;
    int desired_lod_stride(int cx, int cy, int cz, int current_stride = 1) const;
    void refresh_view_rings();
    Mpmc_Queue<Chunk_Result> m_completed_jobs;
    // Задачи загрузки, которые есть на диске: их читает m_disk_reader пачками (см. Chunk_IO).
    Chunk_Residency::DiskQueue<Chunk_Job> m_pending_disk_reads;
    std::thread m_disk_reader;
    // Задачи мешинга: отдельные классы (срочная правка, LOD, первый меш, фоновое обновление)
    // плюс кольцо * 128 и смещённое по направлению движения расстояние. Корзины шириной 16
    // сохраняют заметную детализацию порядка. Сами задачи лежат за unique_ptr: Mesh_Job крупный,
    // а ячейки кольца хранят указатель.
    Priority_Bucket_Queue<std::unique_ptr<Mesh_Job>, 16, 2176, 64> m_pending_mesh_jobs;
    std::atomic<size_t> m_pending_mesh_count{0};
    Mesh_Work_Budget m_mesh_work_budget; // owner only; queued + running + ready
    std::chrono::steady_clock::time_point m_next_memory_sample{};
    void refresh_host_work_budget();
    // Готовые меши тоже сохраняют приоритет исходной задачи. Корзины здесь шире,
    // чем у очереди задач: достаточно 512 уровней, чтобы не сканировать тысячи
    // пустых очередей при каждом извлечении результата. При смене курса игрока
    // результаты пересортировываются по актуальной позиции.
    Priority_Bucket_Queue<std::unique_ptr<Mesh_Result>, 64, 512, 64> m_completed_mesh_jobs;
    // Результаты срочных пересборок (правка блока): применяются раньше обычных, с отдельным лимитом за обновление.
    Mpmc_Queue<Mesh_Result> m_completed_urgent_mesh_jobs;
    // Чанки, которые игрок правил в этом кадре: пересборка ставится один раз за кадр после всех правок.
    Chunk_Coord_Set m_urgent_mesh_set;
    std::deque<glm::ivec3> m_urgent_mesh_list;
    void request_urgent_mesh_rebuild(int cx, int cy, int cz);
    void flush_urgent_mesh_rebuilds();
    // Наименьшее кольцо, где ещё есть нужный, но незагруженный чанк. Меши строятся строго от центра к краю.
    int first_incomplete_ring();
    uint64_t m_ring_cache_epoch = ~0ull;
    uint32_t m_ring_cache_view = ~0u;
    int m_ring_cache_half = -1;
    size_t m_ring_cache_inflight = ~size_t(0);
    int m_ring_cache_value = 0;
    // Осталась ли выгрузка, не уложившаяся в лимит кадра.
    bool m_unload_backlog = false;
    Chunk_Retirement_Scan m_retirement_scan;
    // Defer one visual-backlog rebuild until the old CPU outer ring is drained.
    bool m_gpu_cpu_handoff_dirty = false;
    // Чанки, для которых задача пересборки меша прямо сейчас в очереди/выполняется воркером —
    // не даём поставить вторую задачу поверх (бессмысленно дублирует работу).
    Chunk_Coord_Set m_pending_mesh_rebuilds;
    // Если чанк опять поменялся, пока его пересборка уже была в полёте — не теряем правку:
    // помечаем "досчитать ещё раз" и переставляем задачу заново, когда текущая завершится.
    Chunk_Coord_Set m_mesh_rebuild_requeue;
    // GPU stage bounded to two columns total (queued + executing + CPU validation).
    // CPU workers only submit fully prepared immutable data and never touch GL.
    std::mutex m_gpu_queue_mutex;
    std::deque<Gpu_Batch> m_gpu_pending;
    std::optional<Gpu_Batch> m_gpu_active;
    // Protected by m_job_mutex. Epoch prevents late validation from publishing or
    // decrementing the new world's GPU admission counter after clear().
    std::deque<Gpu_Validation_Job> m_gpu_validation_pending;
    uint64_t m_gpu_validation_epoch = 0;
    std::unique_ptr<Gpu_Worldgen> m_gpu_worldgen;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    OptiCraft::Vulkan::VulkanFrameRuntime* m_vk_worldgen_runtime=nullptr;
    std::unique_ptr<OptiCraft::Vulkan::VulkanMaterialWorldgen> m_vk_worldgen;
#endif
    std::atomic<bool> m_vk_worldgen_ready{false};
    std::atomic<size_t> m_gpu_inflight{0};
    const bool m_legacy_gpu_worldgen_allowed; // fixed before generation workers start
    Legacy_Gpu_Service m_legacy_gpu_service;
    std::atomic<bool> m_gpu_disabled{false};
    std::atomic<int> m_gpu_player_x{std::numeric_limits<int>::min()};
    std::atomic<int> m_gpu_player_z{std::numeric_limits<int>::min()};
    bool m_gpu_force = false;
    int m_gpu_slow_batches = 0;
    uint64_t m_gpu_completed_batches = 0;
    double m_gpu_total_ms = 0.0;
    bool try_submit_gpu_column(Gpu_Batch&& batch, const World_Generator& generator);
    bool finish_gpu_cpu_fallback();
    void publish_gpu_batch_locked(Gpu_Batch&& batch);
    bool queue_gpu_validation(Gpu_Batch&& batch, std::vector<uint32_t>&& materials,
                              Gpu_Material_Result::Encoding encoding);
    void validate_gpu_batch(Gpu_Validation_Job&& job, const World_Generator* generator);
    void pump_gpu_worldgen();
    void pump_gpu_worldgen_impl();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    [[nodiscard]] std::optional<Legacy_Gpu_Service::Loan> lend_vulkan_worldgen(std::thread::id driver) const noexcept;
    void pump_vulkan_worldgen(const Legacy_Gpu_Service::Loan& loan);
#endif
    void return_stalled_gpu_pending_to_cpu();
    void clear_gpu_worldgen();

    std::mutex m_job_mutex;
    std::condition_variable m_job_available;
    bool m_stop_workers = false;

    // Cold regional cave/hydrology calculations are scheduled as distinct jobs in the same
    // worker pool. Columns waiting for a missing region sit here; only warm columns enter
    // the ordinary generation queue. This prevents all workers from blocking on one future.
    std::unordered_map<int64_t, std::vector<Chunk_Column_Job>> m_region_waiting_columns;
    struct Region_Prep_Attempt { uint64_t generation = 0, ticket = 0; uint8_t requested=0; };
    std::unordered_map<int64_t, Region_Prep_Attempt> m_regions_preparing;
    uint64_t m_region_prep_ticket = 0;
    // Bits scheduled for this region/generation: caves=1, rivers=2. They can build in parallel.
    std::unordered_map<int64_t, uint8_t> m_region_prep_queued_mask;


    // Содержимое блоков-контейнеров (сундук/верстак/печь), см. Block_Entity.h — плоская
    // карта по мировым координатам, а не часть Chunk, потому что таких блоков на весь мир
    // единицы по сравнению с обычными. Загружается целиком в set_world_storage (см. .cpp),
    // сохраняется целиком в save_all() — см. Block_Entity_Store.
    Block_Entity_Map m_block_entities;
    bool m_block_entity_snapshot_writable=true; // protect unreadable existing snapshots
    Resident_Tick_Index<Block_Entity> m_processing_entities;
    void index_processing_entity(const glm::ivec3& pos, Block_Entity& entity);
    std::set<std::array<int,3>> m_hoppers;
    // Only resident hoppers participate in Copper Logic. All loaded hoppers
    // tick at 20 Hz; distant saved hoppers stay asleep with frozen cooldowns.
    Hopper_Schedule::Resident_Order m_hoppers_resident;
    uint64_t m_hopper_step=0;
    std::map<std::array<int,3>,uint64_t> m_hopper_ready;
    // Timestamp per unloaded hopper (not a global cap or a per-tick scan).
    // The remaining cooldown is frozen until the chunk becomes resident again.
    std::map<std::array<int,3>,uint64_t> m_hopper_paused_at;
    void set_hopper_chunk_active(int cx, int cy, int cz, bool active);
    void snapshot_hopper_cooldowns();
    void restore_hopper_cooldowns();

    // Растекание жидкостей (вода и т.п.): тики назначаются при правке блоков рядом с жидкостью
    // и при загрузке чанков с текущей водой, см. Fluid_Simulator.
    Fluid_Simulator m_fluids;
    // A fluid tick can change hundreds of cells. Save touched chunks once, and
    // coalesce block-light changes into small 4^3 regions instead of performing
    // a 29^3 flood fill and a disk snapshot for each flowing lava cell.
    bool m_processing_fluid_ticks = false;
    bool m_processing_granular_ticks = false;
    Chunk_Coord_Set m_fluid_save_pending;
    std::deque<glm::ivec3> m_fluid_save_queue;
    // Ставит/связывает/удаляет Block_Entity при постановке/поломке блока-контейнера —
    // вызывается из set_block_world, вынесено отдельно только чтобы не раздувать и без
    // того длинную функцию.
    void sync_block_entity(int wx, int wy, int wz, Block_Types old_type, Block_Types new_type);
    bool set_entity_block_world(glm::ivec3 pos, Chunk& chunk, glm::ivec3 local,
                                Block_Types old_type, Block_Types type, uint8_t meta,
                                std::vector<Item_Stack>* coffer_slots=nullptr);
    std::filesystem::path get_block_entities_path() const;

    // --- Режим захвата области --------------------------------------------------------------
    // Состояние, пока идёт изометрический снимок (см. публичный блок ниже).
    struct Capture_Region {
        int phase = 0; // Capture_Phase, объявлен ниже в public
        int center_cx = 0, center_cz = 0, radius = 0;
        int extra_depth = 1, top_margin = 32;
        int side = 0;           // 2*radius+1 — колонок в области
        int apron_side = 0;     // side+2 — область плюс кольцо в 1 колонку (для соседей при расчёте дна)
        size_t planned_columns = 0;
        std::vector<int> col_min_h, col_max_h;   // по колонкам с кольцом, apron_side^2
        std::vector<int> bottom_cy, top_cy;      // по колонкам области, side^2
        size_t chunks_total = 0;
        bool remesh_pass_done = false;
        size_t dirty_at_meshing_start = 0;
        size_t lighting_columns_total = 0;
    };
    Capture_Region m_capture;
    bool capture_active() const { return m_capture.phase != 0; }
    bool capture_plan_contains(const glm::ivec3& position) const;
    Capture_Clip current_capture_clip() const;
    void capture_finish_planning();

    Chunk_Residency::Retention unload_chunk(int cx, int cy, int cz);
    void enqueue_chunk_load(int cx, int cy, int cz);
    bool enqueue_chunk_column_load(int cx, int cz, std::span<const Chunk_Job> chunks);
    // Приоритет задачи генерации: квадрат расстояния до игрока, вертикаль весит в 4 раза сильнее.
    int chunk_job_priority(int cx, int cy, int cz) const;
    // Лимит одновременно запрошенных чанков: растёт со скоростью игрока.
    size_t max_inflight_chunks() const;
    // Пересчитывает вертикальное окно по скорости и дальности; true, если оно изменилось.
    bool update_vertical_window();
    // Пересчёт приоритетов всех задач в очереди после смены чанка игроком; задачи вне окна загрузки
    // снимаются (их запись в m_requested_chunks тоже чистится, чтобы чанк можно было поставить снова).
    void reprioritize_pending_jobs();
    // То же для задач мешинга: приоритет пересчитывается по текущему кольцу и расстоянию (задачи не снимаются).
    void reprioritize_pending_meshes();
    void reprioritize_completed_meshes();
    bool save_chunk_to_disk(const Chunk& chunk,bool force=false) const;
    void enqueue_mesh_rebuild(int cx, int cy, int cz, bool urgent = false, int lod_stride = 0,
                              Chunk* arrival_target = nullptr);
    bool is_chunk_wanted(const glm::ivec3& position) const;
    void start_workers();
    void disk_reader_loop();
    bool requeue_generation(const Chunk_Job& job);
    void publish_chunk_result(Chunk_Result result,bool visualPriority=false);
    void publish_mesh_result(Mesh_Result result);
    bool publish_generation_job(Generation_Job& job, int priority, uint64_t generation);
    void fail_region_preparation(const Region_Prep_Job& job);
    bool enqueue_generation_column(Chunk_Column_Job column);
    bool park_generation_column(Chunk_Column_Job& column,uint8_t missing_parts);
    void schedule_region_preparation_locked(int chunk_x, int chunk_z, uint64_t generation_id,
                                            int priority, int64_t region_key, uint8_t missing_parts);
    // Starts cave/hydrology region work before the player reaches a region boundary.
    // These are background jobs; no chunk worker waits on a cold region future.
    void prewarm_generation_regions_near_player();
    void stop_workers();
    void worker_loop(bool mesh_dedicated = false);


public:
    using Visual_Block_Light = Light_System::Visual_Block_Light;
    // Select a bounded number of nearest known block emitters; never scan all
    // voxels or all loaded chunks per frame. Baked block-light remains present
    // for emitters not in this camera-local list (including GPU-only chunks).
    std::vector<Visual_Block_Light> collect_visual_block_lights(
        const glm::vec3& eye, size_t max_lights=16) const;
    std::vector<Torch_Flame::Emitter> collect_torch_flames(glm::vec3 eye) const;
    // Загружен ли чанк (нужен менеджеру посевов: вне загруженной зоны ничего не растёт).
    bool is_chunk_loaded(int cx, int cy, int cz) const;
    bool precipitation_open_column(glm::ivec3 from,bool air_only=false);
    // Owner-only near weather snapshot. Unknown columns are not rendered.
    std::optional<int> rain_visual_floor(int wx,int wz,int y_low,int y_top,bool* solid_surface=nullptr,bool* snow_surface=nullptr);
    struct Beacon_Pulse {glm::ivec3 position; uint8_t tier,focus; bool upgrade=false,regeneration=false;};
    int expedition_beacon_level(glm::ivec3 position);
    void nearby_expedition_beacons(glm::vec3 player,std::vector<Beacon_Pulse>& pulses);
    // Queue missing regional generation data without blocking the calling thread.
    void request_generation_region(int chunk_x, int chunk_z);

    explicit Chunk_Manager(int load_radius = Config::chunk_load_radius, bool allow_legacy_gpu_worldgen = true,
                           bool graphics_owned_legacy_worldgen = false);
    bool legacy_gpu_worldgen_allowed() const noexcept { return m_legacy_gpu_worldgen_allowed; }
    bool legacy_gpu_worldgen_graphics_owned() const noexcept { return m_legacy_gpu_service.split(); }
    // Frontend only; never touches resident chunks. Startup/capture may also service on this owner.
    void service_graphics_worldgen() { if (m_legacy_gpu_service.split()) pump_gpu_worldgen(); }
    ~Chunk_Manager();

    void set_rift_equipment_rewards(bool enabled) noexcept { m_rift_equipment_rewards=enabled; }
    void set_world_generator(std::shared_ptr<const World_Generator> generator) {
        // World changes create a new manager; rebinding would invalidate raw
        // generator references in pooled chunks and already accepted jobs.
        if (!generator || world_generator()) throw std::logic_error("Invalid world generator binding");
        cancel_all_gpu_promotions();
        clear_gpu_worldgen();
        {
            std::lock_guard lock(m_job_mutex);
            m_world_generator = generator.get();
            m_generator_binding.bind(std::move(generator));
        }
        m_light_system.clear();
    }
    // Генератор мира (для запросов биома, например спавном мобов); nullptr, если не задан.
    const World_Generator* world_generator() const noexcept { return m_generator_binding.get(); }
    // World-owner snapshot, visual only. The render frame owns the immutable copy.
    std::shared_ptr<const Chunk_Residency::SurfaceFrame> surface_preview_snapshot()const noexcept{return m_surface_preview_frame;}
    std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> far_horizon_snapshot()const noexcept{return m_far_horizon?m_far_horizon->snapshot():nullptr;}
    // Loading frontend calls only with the simulation owner parked.
    bool collect_far_horizon_loading(){return m_far_horizon&&m_far_horizon->collect_finished();}
    void set_far_loading_mesh_sink(Chunk_Residency::Far_Loading_Mesh_Sink sink){m_far_loading_mesh_sink=std::move(sink);}
    std::shared_ptr<const Chunk_Residency::Far_Saved_Frame> far_saved_snapshot()const noexcept{return m_far_saved_lane?m_far_saved_lane->snapshot():nullptr;}
    bool far_horizon_ready()const noexcept{return !m_far_horizon||(m_far_horizon->ready()&&
        (!m_far_horizon->snapshot()||m_far_bootstrap_done||!m_gpu_persistence_region));}
    Chunk_Residency::Far_Horizon_Window far_horizon_window()const;
    std::shared_ptr<const World_Generator> world_generator_snapshot() const noexcept { return m_generator_binding.lease(); }
    // Загружает world_file/generation_folder И связанный с ним Block_Entity_Store
    // (содержимое сундуков/печей/верстаков этого пресета генерации) — раньше это
    // был тривиальный inline-сеттер двух полей, теперь ещё и файловый I/O, поэтому
    // вынесен в .cpp.
    void set_world_storage(const World_File& world_file, const std::string& generation_folder);
    void set_texture_atlas(const Texture_Atlas& atlas) { m_texture_atlas = &atlas; }

    // Дальность прорисовки/загрузки в чанках. Меняется из меню настроек: чанки за
    // новой границей выгружаются на следующем update_player_position, недостающие
    // ставятся в очередь генерации.
    void set_load_radius(int radius);
    void set_gpu_generation_cpu_radius(int radius);
    int gpu_generation_cpu_radius() const noexcept { return m_gpu_world_window_view.read().cpu_radius; }
    int get_load_radius() const { return m_load_radius; }
    // Полуширина окна по высоте в чанках (Config::vertical_render_min..max). Меняется из настроек.
    void set_vertical_radius(int half);
    int get_vertical_radius() const { return m_vertical_normal; }

    void load_around(int player_cx, int player_cz);
    void unload_distant(int center_cx, int center_cz, int max_distance);
    void update_player_position(float player_x, float player_y, float player_z,
                                float body_height=Config::player_height);
    void collect_finished_chunks();
    // Explicit GPU-only authority must be established by the caller BEFORE
    // reservation and retained through commit. A renderer light-owner flag is
    // not sufficient. No concurrent producer may modify the source meanwhile.
    // Only never-saved, absent CPU chunks are eligible. Owner thread only.
    // Establish before submitting a GPU-only source. Claims survive canceled
    // promotions and window/backend resets; release only after stream retirement
    // (or failed admission). Owner thread; detach/resolve claims before world replacement.
    // Optional owner-thread producer, called before CPU admission from the
    // existing prioritized backlog. It may only enqueue work (no reentry into
    // the manager/stream), returning true if it takes responsibility for the
    // claim. Rejected/throwing work must not publish. Accepted work must later
    // submitClaimedGpuChunk or cancel its claim, even after camera movement.
    // Replacing/detaching a producer revokes its unbound policy claims only.
    // Bound claims still require acknowledged retirement.
    // Foreign ingress: install/revoke policy only in the world-owner drain.
    Gpu_Producer_Session request_gpu_generation_producer(Gpu_Generation_Producer producer) {
        return m_gpu_producer_inbox.submit(std::move(producer));
    }
    void drain_gpu_generation_stop(bool closing=false);
    // World owner ONLY, after the entire GPU producer/stream/device is destroyed.
    // All GPU-only claims refer to reproducible, initially unsaved chunks.
    size_t recover_detached_gpu_claims();
    uint64_t claim_gpu_chunk(const glm::ivec3& position, Dimension_Id dimension, bool restore=false);
    bool gpu_chunk_claim_current(const glm::ivec3& position,uint64_t claim) const;
    // Foreign-thread status queries must use this stable, read-only handle.
    // A positive response is advisory: the owner rechecks before commit.
    std::shared_ptr<const OptiCraft::Gpu_Claim_Read_View> gpu_claim_read_view() const noexcept {
        return m_gpu_claim_read_view;
    }
    // Foreign ingress only. The owner validates the claim and storage binding.
    using Gpu_Persistence_Region_Request = OptiCraft::Gpu_Persistence_Region_Inbox<Region_File>;
    Gpu_Persistence_Region_Request::Handle request_gpu_chunk_persistence_region(
        const glm::ivec3& position,Dimension_Id dimension,uint64_t claim) noexcept {
        return m_gpu_persistence_region_inbox.submit({position.x,position.y,position.z,
            static_cast<uint16_t>(dimension),claim});
    }
    // Pending claim can be canceled until source admission starts. A bound
    // claim may only be released on failed admission or confirmed retirement.
    bool bind_gpu_chunk_claim(const glm::ivec3& position,Dimension_Id dimension,uint64_t claim);
    // Foreign ingress: the world owner validates and binds before Vulkan submits.
    OptiCraft::Gpu_Claim_Publication_Inbox::Ticket request_gpu_claim_publication(
        const glm::ivec3& position,Dimension_Id dimension,uint64_t claim,uint64_t generation) noexcept {
        return m_gpu_claim_publication_inbox.submit({position.x,position.y,position.z,
            static_cast<uint16_t>(dimension),claim,generation});
    }
    size_t drain_gpu_claim_publications(bool closing=false);
    bool cancel_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim);
    // Safe foreign-thread ingress. Does not read or mutate ANY world state.
    // Owner applies exact-claim cancellations at the next update or detach.
    bool defer_gpu_chunk_claim_cancel(const glm::ivec3& position,uint64_t claim,uint64_t generation);
    // Chunk_Manager owner thread only, never during an outstanding physics batch.
    size_t drain_deferred_gpu_claim_cancels(bool world_transition=false);
    size_t pending_gpu_claim_cancels() const {return m_gpu_claim_cancel_inbox.pending();}
    // Only the graphics owner may enqueue a confirmed GPU retirement.
    // CPU exclusion stays pinned until the world owner acknowledges it.
    bool defer_retired_gpu_chunk_release(const glm::ivec3& position,uint64_t claim) noexcept {
        return m_gpu_claim_read_view->request_retirement(position.x,position.y,position.z,claim);
    }
    size_t drain_retired_gpu_chunk_releases(bool closing=false);
    bool release_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim);
    uint64_t reserve_gpu_chunk_promotion(const glm::ivec3& position, Dimension_Id dimension,
                                         uint64_t claim=0);
    bool cancel_gpu_chunk_promotion(uint64_t ticket);
    OptiCraft::Gpu_Promotion_Request_Inbox::Handle request_gpu_chunk_promotion(
        const glm::ivec3& position, Dimension_Id dimension, uint64_t claim) noexcept {
        return m_gpu_promotion_request_inbox.submit({position.x,position.y,position.z,
            static_cast<uint16_t>(dimension),claim});
    }
    size_t drain_gpu_promotion_requests(bool closing=false);
    bool gpu_promotion_ticket_active(uint64_t ticket) const {
        return m_gpu_promotion_cancel_inbox.active(ticket);
    }
    // Foreign cancellation ingress; only the world owner drains it.
    bool defer_gpu_chunk_promotion_cancel(uint64_t ticket) {
        return m_gpu_promotion_cancel_inbox.request(ticket);
    }
    size_t drain_gpu_chunk_promotion_cancels();
    OptiCraft::Gpu_Promotion_Commit_Inbox::Handle submit_gpu_promotion_commit(
        OptiCraft::Gpu_Promotion_Commit_Inbox::Payload payload) noexcept {
        return m_gpu_promotion_commit_inbox.submit(std::move(payload));
    }
    size_t drain_gpu_promotion_commits(bool closing=false);
    size_t drain_gpu_persistence_regions(bool closing=false);
    Gpu_World_Streaming::Window gpu_world_window() const noexcept {
        return m_gpu_world_window_view.read();
    }
    // Забирает готовые асинхронные пересборки мешей и применяет их к живым чанкам
    // (или тихо отбрасывает результат, если чанк успели выгрузить, пока задача летала).
    // Нужно звать каждый кадр, как и collect_finished_chunks — см. Game.cpp.
    void collect_finished_mesh_jobs();
    void rebuild_dirty_chunks();
    // Only before destroying/replacing this manager: cancel the old dimension's
    // queues and join workers before clearing chunks and their backing pool.
    void prepare_for_reload();
    void clear(); // requires a successful save_all() and stopped workers
    // Сохраняет все изменённые чанки и сбрасывает индекс region-файла на диск.
    // Зовётся из деструктора (то есть на выходе из игры) и доступна отдельно,
    // если понадобится ручное сохранение мира по кнопке.
    bool save_all(std::shared_ptr<Checkpoint_Chunk_Overlay>* checkpoint_overlay=nullptr,bool* checkpoint_busy=nullptr);
    // Optional owner hint only. Full save_all still scans authoritative dirty revisions.
    void note_work_snapshot_dirty(const Chunk& chunk)const noexcept;
    // World owner holds this scope from before drain through checkpoint publication.
    void set_autosave_preparation(bool preparing)noexcept {
        m_autosave_preparing.store(preparing,std::memory_order_relaxed);
    }
    [[nodiscard]] auto pause_procedural_writes(bool discard_optional=false) { return m_chunk_io->pause_procedural_writes(discard_optional); }

    Chunk* get_chunk(int cx, int cy, int cz);
    const Chunk* get_chunk(int cx, int cy, int cz) const;

    Block_Types get_block_world(int wx, int wy, int wz) const;
    // Электрические схемы видят только уже опубликованные чанки.
    Block_Types get_loaded_block_world(int wx,int wy,int wz) const;
    // meta — метаданные нового блока (ориентация/активность, см. Block_Meta); 0 по умолчанию.
    bool set_block_world(int wx, int wy, int wz, Block_Types type, uint8_t meta = 0);
    // Only a freshly verified owner may advance an anvil. If it crumbles,
    // reserve the remaining slot contents before writing Air and publish once
    // after the commit. The prepared publication must not allocate or throw.
    using Anvil_Spill_Reserve=std::function<bool(std::span<const Item_Stack>,std::function<void()>&)>;
    bool advance_anvil_wear_world(glm::ivec3 pos,const Block_Entity* expected,Block_Types observed,
                                  const Anvil_Spill_Reserve& prepare_spill={});
    // One vertical gravity step for the stateful anvil. Both cells and the
    // destination owner are admitted before committing; contents and facing move once.
    bool move_gravity_anvil_world(glm::ivec3 from,glm::ivec3 to,Block_Types anvil,uint8_t anvil_meta,
                                  Block_Types displaced,uint8_t displaced_meta);
    bool place_coffer_world(glm::ivec3 pos,const Item_Stack& item);
    bool freeze_surface_source(glm::ivec3 pos);
    // Two distinct cells, same target ID, neither cell may contain a block entity.
    // On success both primary writes are committed; secondary effects may retry.
    bool set_block_pair_world(glm::ivec3 a, glm::ivec3 b, Block_Types type,
                              uint8_t meta_a, uint8_t meta_b);

    // Strict bounded transaction for piston edits (unique positions, no block entities).
    // False means no primary writes. Copper Logic owns its ordered NC notifications.
    bool set_piston_blocks_world(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                 const std::vector<uint8_t>& metadata);

    // Destruction, piston-head retraction and primed TNT movement. All cells must be loaded and unique.
    bool set_blast_blocks_world(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                const std::vector<uint8_t>& metadata);

    // A gravity wave keeps normal edits and urgent geometry, but shares the
    // bounded snapshot queue and tiled block-light work with fluid simulation.
    template<class Fn> decltype(auto) with_granular_updates(Fn&& fn) {
        struct Restore { bool& flag; bool previous; ~Restore(){ flag=previous; } };
        Restore guard{m_processing_granular_ticks,m_processing_granular_ticks};
        m_processing_granular_ticks=true;
        return fn();
    }

    // Strict dynamic transaction for trees/structures; optional pre-filled new chests.
    // Existing containers and other block entity types are protected.
    // Repeated positions use the last requested ID and optional metadata (zero by default).
    // On rejection neither blocks nor out_changed are modified.
    bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                    std::vector<glm::ivec3>& out_changed, Block_Entity_Map* prepared_chests = nullptr,
                                    const std::vector<uint8_t>* metadata = nullptr);

    // Main simulation thread only; generation/streaming workers do not call this listener.
    void set_block_change_listener(std::function<void(glm::ivec3,std::optional<Old_Block>)> listener) {
        m_block_change_listener=std::move(listener);
    }
    // Batch candidates only; called on the owner before exact visibility commit.
    void set_attachment_arrival_listener(std::function<void(std::vector<glm::ivec3>,std::vector<glm::ivec3>)> listener) {
        m_attachment_arrival_listener=std::move(listener);
    }
    void set_copper_arrival_listener(std::function<void(glm::ivec3,Block_Types,uint8_t)> listener) {
        m_copper_arrival_listener=std::move(listener);
    }
    // Пакетная запись многих блоков (дерево растёт — тысячи клеток). Поведение то же, что у
    // set_block_world по каждой клетке по порядку, но свет пересчитывается один раз на общую
    // коробку, а меши помечаются по одному разу. Записанные клетки добавляются в out_changed.
    void set_blocks_world_batch(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                std::vector<glm::ivec3>& out_changed,
                                const std::vector<uint8_t>* metadata = nullptr);
    uint8_t get_block_meta_world(int wx, int wy, int wz) const;
    // Меняет только метаданные уже стоящего блока (печь загорелась, сменила текстуру).
    // Возвращает false, если чанк не загружен или значение не изменилось.
    bool set_block_meta_world(int wx, int wy, int wz, uint8_t meta);
    // Owner-thread single-cell edit with recoverable secondary effects (farming).
    bool set_plant_block_world(glm::ivec3 pos, Block_Types type, uint8_t meta = 0);
    // Player placement: primary commit followed by recoverable effects; no
    // success for no-op placement or replacement of existing block entities.
    bool place_player_block_world(glm::ivec3 pos, Block_Types type, uint8_t meta = 0);
    // 0, если чанк на этой позиции не загружен — свет за пределами загруженного мира просто
    // не считается (в отличие от блоков, для которых есть фолбэк на World_Generator).
    uint8_t get_light_world(int wx, int wy, int wz) const;
    uint8_t get_packed_light_world(int wx, int wy, int wz) const;
    int get_rift_sensor_sky(glm::ivec3 pos) const;
    glm::ivec3 get_chunk_coords_for_world(int wx, int wy, int wz) const;

    std::vector<Renderable_Chunk> get_renderable_chunks(
        const Frustum* frustum = nullptr,
        const glm::vec3* camera_position = nullptr,
        int flora_render_distance_chunks = -1,
        bool spectator = false,
        bool retain_offscreen = false // publish all immutable meshes; frustum is only a priority hint
    );
    const std::vector<Renderable_Chunk>& get_vulkan_resident_chunks();
    std::shared_ptr<const OptiCraft::Vulkan::PreparedChunk> exact_visual_snapshot(int x,int y,int z)const noexcept;
    size_t deferred_interior_count()const noexcept{return m_deferred_interior.size();}
    std::optional<Chunk_Residency::Deferred_Interior::Position> first_deferred_interior()const noexcept{
        return m_deferred_interior.first_pending();
    }
    bool is_interior_deferred(int x,int y,int z)const noexcept{return deferred_interior(x,y,z);}
    size_t exact_visual_count()const noexcept{return m_exact_visual.size();}
    size_t exact_visual_bytes()const noexcept{return m_exact_visual.bytes();}
    void set_vulkan_primary(bool enabled);
    // World owner only, from the current simulation view or parked loading.
    void set_surface_view_direction(float x,float z)noexcept;
    void set_surface_proxy_fade_allowed(bool enabled)noexcept{m_surface_proxy_fade_allowed.store(enabled,std::memory_order_relaxed);}
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    void set_vulkan_worldgen(OptiCraft::Vulkan::VulkanFrameRuntime* runtime);
#endif
    uint64_t vulkan_resident_epoch() const noexcept { return m_chunk_set_epoch; }
    std::vector<glm::ivec3> take_unloaded_chunk_positions();

    // Block_Entity блока-контейнера в этой позиции, если он там есть (nullptr иначе).
    // Неконстантная версия — для открытого контейнера (кладём/берём предметы), константная —
    // для рендера/сериализации, которым нельзя случайно его создать/испортить.
    Block_Entity* get_block_entity(int wx, int wy, int wz);
    const Block_Entity* get_block_entity(int wx, int wy, int wz) const;
    // Другая половина двойного сундука, если entity в этой позиции связана (has_pair()) —
    // nullptr, если не связана или партнёр почему-то отсутствует (рассинхрон не должен
    // происходить штатно, но лучше молча вести себя как одиночный сундук, чем упасть).
    Block_Entity* get_paired_block_entity(int wx, int wy, int wz);

    // Тик блоков с внутренним состоянием — сейчас это печи: горение топлива, прожарка,
    // выдача результата. Печь в незагруженном чанке не тикает (как в Minecraft).
    struct Furnace_Audio {glm::ivec3 position{};bool completed=false;int record_track=-1;bool record_restart=false;};
    struct Furnace_Audio_Batch {std::array<Furnace_Audio,8> events{};unsigned count=0;glm::vec3 listener{};};
    using Entity_Signal_Change=std::function<void(glm::ivec3)>;
    using Brew_Commit=std::function<void(glm::ivec3)>;
    using Spawner_Tick=std::function<void(glm::ivec3,Block_Entity&)>;
    Block_Entity* record_playlist_chest(glm::ivec3 record);
    void update_block_entities(float delta_time,Furnace_Audio_Batch* audio=nullptr,
                               const Entity_Signal_Change& signal_change={},const Brew_Commit& brewed={},const Spawner_Tick& spawn={});
    void ensure_hopper(glm::ivec3 pos);
    struct Hopper_Composter {
        std::function<bool(glm::ivec3,Block_Entity&)> feed;
        std::function<bool(glm::ivec3,Block_Entity&)> collect;
    };
    void update_hoppers(const std::function<bool(glm::ivec3)>& powered,
                        const std::function<bool(glm::ivec3,Block_Entity&)>& collect = {},
                        const Hopper_Composter& composter = {},
                        const std::function<void(glm::ivec3)>& chest_changed = {},
                        const std::function<bool(glm::ivec3,Block_Entity&)>& push_mobile = {});

    // Один шаг симуляции жидкостей; звать каждый кадр рядом с update_block_entities.
    void update_fluids(float delta_time);
    void tick_cold_melt(float dt,glm::ivec3 center);
    bool block_light_stable_for_simulation()const noexcept{return !m_light_system.work_state().block_pending();}
    bool light_stable_for_simulation()const noexcept{return m_light_system.work_state().stable();}

    // --- Захват области (изометрический снимок мира) -----------------------------------------
    // Грузит и строит меши для квадрата (2R+1)x(2R+1) чанков вокруг (center_cx, center_cz) —
    // намного дальше обычной дальности прорисовки. Чтобы это поместилось в память, по вертикали
    // для каждой колонки берётся только нужный диапазон слоёв (от самой низкой точки рельефа
    // вокруг до верха рельефа плюс запас на деревья), а не всё окно +-8 чанков.
    // Обычная загрузка/выгрузка вокруг игрока на это время отключена; end_capture_region()
    // возвращает всё как было.
    enum class Capture_Phase { Inactive = 0, Planning, Generating, Lighting, Meshing, Ready };
    struct Capture_Status {
        Capture_Phase phase = Capture_Phase::Inactive;
        float progress = 0.0f;     // 0..1 по всем фазам
        size_t chunks_total = 0;
        size_t chunks_loaded = 0;
    };
    void begin_capture_region(int center_cx, int center_cz, int radius,
                              int extra_depth_layers, int top_margin_blocks);
    // Один шаг подготовки области; звать каждый кадр, пока фаза не станет Ready.
    void pump_capture_region();
    Capture_Status get_capture_status() const;
    void end_capture_region();

    bool is_chunk_load_requested(int x,int y,int z) const { return m_requested_chunks.contains(x,y,z); }
    size_t get_loaded_count() const { return m_chunks.size() - size_t(m_chunk_arrival.pending()); }
    // Версии для расчёта медной сети: видимость и содержимое читаются владельцем мира.
    uint64_t copper_resident_version() const noexcept {return m_chunk_set_epoch;}
    uint64_t copper_chunk_version(glm::ivec3 pos) const {
        const auto* chunk=get_chunk(pos.x,pos.y,pos.z);
        return chunk?chunk->get_blocks_version():0;
    }
    // Owner-thread read-only traversal; callback must not mutate resident chunks.
    template<class Visitor>
    void for_each_loaded_chunk_position(Visitor&& visitor) const {
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr&) { if (m_chunk_arrival.visible(key)) visitor(key); });
    }
    size_t gpu_visual_scan_count() const noexcept {return m_gpu_visual_backlog.size();}
    size_t gpu_visual_scan_position() const noexcept {return m_gpu_visual_cursor;}

    // Для отладочного оверлея (F3+F4): сколько чанков сейчас в работе.
    struct Chunk_Work_Stats {
        size_t mesh_pending = 0;     // чанки, ждущие пересборки меша
        size_t mesh_requeued = 0;    // пересборки, отложенные до готовности соседей
        size_t loads_requested = 0;  // чанки, запрошенные у генератора/диска, но ещё не пришедшие
        size_t generation_jobs_queued = 0;
        size_t mesh_jobs_queued = 0;
        size_t columns_backlogged = 0;
    };
    Chunk_Work_Stats get_work_stats() const {
        return {m_pending_mesh_rebuilds.size(), m_mesh_rebuild_requeue.size(),
                m_requested_chunks.size(), m_pending_job_count.load(std::memory_order_relaxed),
                m_pending_mesh_count.load(std::memory_order_relaxed),
                m_column_load_backlog.size() - std::min(m_column_load_backlog_cursor, m_column_load_backlog.size())};
    }
};

#endif //OPTICRAFT_CHUNK_MANAGER_H
