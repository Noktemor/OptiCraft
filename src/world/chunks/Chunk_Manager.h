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
#include <mutex>
#include <queue>
#include <thread>
#include <optional>
#include <variant>
#include <vector>
#include <glm/glm.hpp>
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Table.h"
#include "world/chunks/Chunk_Slot_Pool.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include "world/storage/Chunk_IO.h"
#include "utils/concurrency/Mpmc_Queue.h"
#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <deque>
#include "world/blocks/Block_Entity_Store.h"
#include "math/Hash_Utils.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/storage/World_File.h"
#include "world/fluids/Fluid_Simulator.h"
#include "world/logic/Hopper_Schedule.h"

class Texture_Atlas;
class Frustum;
class Gpu_Worldgen;
namespace OptiCraft::Vulkan {class VulkanFrameRuntime;class VulkanMaterialWorldgen;}

struct Renderable_Chunk {
    glm::ivec3 position; // (chunk_x, chunk_y, chunk_z)
    const Chunk_Meshes* meshes = nullptr;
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
class Chunk_Manager {
public:
    struct Gpu_Generation_Request {
        glm::ivec3 position;
        Dimension_Id dimension;
        uint64_t claim;
        uint64_t generation;
    };
    using Gpu_Generation_Producer=std::function<bool(const Gpu_Generation_Request&)>;
private:
    std::function<void(glm::ivec3)> m_block_change_listener;
    struct Chunk_Job {
        glm::ivec3 position;
        uint64_t generation_id;
        // Ниже = обрабатывается раньше. Считается при постановке в очередь.
        int priority;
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
    };

    // Persistent prioritized backlog for the current streaming window. Without this
    // cache, every time a few requests completed load_around() rescanned and sorted
    // the entire render-distance square again (41x41 columns at 20 chunks).
    std::vector<Chunk_Column_Job> m_column_load_backlog;
    size_t m_column_load_backlog_cursor = 0;
    // GPU-only requests have their own scan cursor: CPU worker saturation must
    // never prevent the Vulkan producer from filling free owned slots.
    std::vector<glm::ivec3> m_gpu_visual_backlog;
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
        std::vector<uint32_t> overlay_sky;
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
    };
    using Generation_Job = std::variant<Chunk_Column_Job, Chunk_Build_Job>;

    struct Chunk_Result {
        glm::ivec3 position;
        uint64_t generation_id;
        Chunk_Ptr chunk;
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
    };

    // Хранилище загруженных чанков: open-addressing (Robin Hood) вместо chaining hash map —
    // см. подробное обоснование в Chunk_Table.h. get_chunk() вызывается на каждое чтение
    // блока/света и на каждый видимый чанк при рендере каждый кадр, так что устройство ЭТОЙ
    // структуры — самое горячее место во всём Chunk_Manager.
    // Слоты под чанки. Объявлен ДО m_chunks и очереди результатов: уничтожается последним, поэтому
    // делетеры Chunk_Ptr всегда находят живой пул.
    std::unique_ptr<Chunk_Slot_Pool> m_chunk_pool;
    // Буферный слой диска: пачками пишет и читает регионы, не заставляя главный поток ждать диск.
    std::unique_ptr<Chunk_IO> m_chunk_io;
    Chunk_Table m_chunks;
    // Меняется при загрузке, выгрузке и замене чанков: по нему кэш обхода достижимости знает, что набор изменился.
    uint64_t m_chunk_set_epoch = 0;
    const uint64_t m_chunk_lookup_identity;
    // Тот же open-addressing, что и у m_chunks, но без нагрузки-значения — только координаты
    // "в полёте": запрошенные к генерации, ожидающие пересборки меша, требующие повторной
    // пересборки. См. Chunk_Coord_Set в Chunk_Table.h.
    Chunk_Coord_Set m_requested_chunks;
    // Owner-thread only. A reservation is separate from CPU worker requests:
    // stale worker completions cannot erase it. Match the readback concurrency.
    struct Promotion_Reservation { uint64_t ticket=0; glm::ivec3 position{}; uint64_t claim=0; };
    // Long-lived GPU authority, separate from the two in-flight readbacks.
    struct Gpu_Chunk_Claim { uint64_t serial=0; bool bound=false; bool policy=false; };
    std::unordered_map<glm::ivec3,Gpu_Chunk_Claim,Chunk_Key_Hash> m_gpu_chunk_claims;
    // Claims are only lightweight ownership tokens, not GPU allocations. The
    // old 4096 ceiling could permanently block a 12K+ resident GPU ring;
    // actual allocation remains capped by OwnedWorldRuntime residency budgets.
    static constexpr size_t k_max_gpu_chunk_claims=32768;
    bool cpu_generation_excluded(const glm::ivec3& position) const;
    Gpu_Generation_Producer m_gpu_generation_producer;
    int m_gpu_generation_cpu_radius=6;
    std::chrono::steady_clock::time_point m_next_gpu_visual_retry{};
    bool gpu_generation_candidate(const glm::ivec3& position) const;
    void prune_gpu_generation_claims(bool all_pending=false);
    void offer_gpu_generation(const glm::ivec3& position,Gpu_World_Streaming::Budget& budget);
    void pump_gpu_visual_streaming();
    std::array<Promotion_Reservation,2> m_promotions{};
    // A wholesale CPU queue reset may leave workers holding old jobs that
    // can still write to disk. Until per-job authority is tracked, reject
    // promotions after such a reset for the rest of this manager's lifetime.
    bool m_promotion_tracking_safe=true;
    bool m_promotion_storage_bound=false;
    static inline std::atomic<uint64_t> s_promotion_ticket{0};
    static uint64_t allocate_promotion_ticket() noexcept;
    bool promotion_reserved(const glm::ivec3& position) const;
    bool promotion_eligible(const glm::ivec3& position);
    void cancel_all_gpu_promotions();
    void register_arrived_chunk(Chunk_Result result);

    // recompute_sky_lighting() normally runs once the whole load wave has drained (see the
    // comment at its call site) — but m_requested_chunks can stay non-empty indefinitely
    // during continuous exploration (load_around keeps adding new edge chunks faster than
    // they finish) or with a large render distance, so "wait for exactly empty" alone could
    // leave the world dark far longer than intended, or in the worst case never trigger at
    // all for the whole session. This tracks which (chunk_x, chunk_z) columns have gained a
    // newly loaded chunk since the last recompute — packed as (x<<32)|z, same scheme as the
    // column_key used inside recompute_sky_lighting — so collect_finished_chunks can also
    // force a recompute periodically as a fallback, scoped to just those columns rather than
    // the whole loaded world (a full-world redo running several times a second is what
    // previously made the game hang).
    std::unordered_set<uint64_t> m_columns_pending_sky_recompute;
    // Изменённые игроком колонки нуждаются не только в прямом солнечном свете, но и в
    // горизонтальном распространении в пещеры. Флаг идёт отдельно, чтобы обычная загрузка
    // чанка оставалась дешёвой, а полная relight-работа выполнялась лениво по бюджету кадра.
    struct Sunlight_Height_Column {
        // Абсолютный Y верхнего блока, непрозрачного для солнечного света; world_min_y-1 = пусто.
        std::array<int16_t, Config::chunk_size * Config::chunk_size> top{};
        // Высоты рельефа из генератора — они не меняются, поэтому считаются один раз на колонку. Раньше каждый
        // пересчёт колонки (а он идёт после прихода каждого её чанка) заново делал 1024 вызова get_height.
        std::array<int16_t, Config::chunk_size * Config::chunk_size> generated{};
        bool generated_valid = false;
    };
    // Кэш 2D heightmap на каждую загруженную/обновлявшуюся X/Z-колонку. Заполняется из
    // локальных карт высот чанков + базовой высоты генератора, а не повторным проходом по Y.
    std::unordered_map<uint64_t, Sunlight_Height_Column> m_sunlight_heightmap;
    struct Pending_Sky_Edit {
        int world_x = 0;
        int world_z = 0;
        int min_y = 0;
        int max_y = 0;
    };
    // Дедуплицированные X/Z-колонки правок: если игрок быстро ломает несколько блоков
    // в одной вертикальной колонке, свет пересчитывается один раз по итоговому состоянию.
    std::unordered_map<uint64_t, Pending_Sky_Edit> m_pending_sky_edits;
    int m_frames_since_sky_recompute = 0;
    // Сколько кадров подряд колонку света неба откладывали, потому что приём чанков уже занял время кадра.
    int m_sky_defer_frames = 0;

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
    // Остались ли в окне незапрошенные чанки (load_around упёрся в лимит очереди). Тогда
    // update_player_position доливает их по мере освобождения очереди.
    bool m_load_backlog = false;

    const World_Generator* m_world_generator = nullptr;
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
    // Задачи генерации: корзины по приоритету, без замков (см. Priority_Bucket_Queue).
    // Regional cache preparation must not be starved behind a continuous mesh queue.
    // It is a small, mutex-protected priority deque and is popped before mesh jobs.
    std::deque<Region_Prep_Job> m_pending_region_prep_jobs;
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
    std::deque<Chunk_Job> m_pending_disk_reads;
    std::thread m_disk_reader;
    // Задачи мешинга: отдельные классы (срочная правка, LOD, первый меш, фоновое обновление)
    // плюс кольцо * 128 и смещённое по направлению движения расстояние. Корзины шириной 16
    // сохраняют заметную детализацию порядка. Сами задачи лежат за unique_ptr: Mesh_Job крупный,
    // а ячейки кольца хранят указатель.
    Priority_Bucket_Queue<std::unique_ptr<Mesh_Job>, 16, 2176, 64> m_pending_mesh_jobs;
    std::atomic<size_t> m_pending_mesh_count{0};
    // Готовые меши тоже сохраняют приоритет исходной задачи. Корзины здесь шире,
    // чем у очереди задач: достаточно 512 уровней, чтобы не сканировать тысячи
    // пустых очередей при каждом извлечении результата. При смене курса игрока
    // результаты пересортировываются по актуальной позиции.
    Priority_Bucket_Queue<std::unique_ptr<Mesh_Result>, 64, 512, 64> m_completed_mesh_jobs;
    // Результаты срочных пересборок (правка блока): применяются раньше обычных и без лимита на кадр.
    Mpmc_Queue<Mesh_Result> m_completed_urgent_mesh_jobs;
    // Чанки, которые игрок правил в этом кадре: пересборка ставится один раз за кадр после всех правок.
    Chunk_Coord_Set m_urgent_mesh_set;
    std::vector<glm::ivec3> m_urgent_mesh_list;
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
    std::atomic<bool> m_gpu_disabled{false};
    std::atomic<int> m_gpu_player_x{std::numeric_limits<int>::min()};
    std::atomic<int> m_gpu_player_z{std::numeric_limits<int>::min()};
    bool m_gpu_force = false;
    int m_gpu_slow_batches = 0;
    uint64_t m_gpu_completed_batches = 0;
    double m_gpu_total_ms = 0.0;
    bool try_submit_gpu_column(Gpu_Batch&& batch, const World_Generator& generator);
    void publish_gpu_batch(Gpu_Batch&& batch);
    void publish_gpu_batch_locked(Gpu_Batch&& batch);
    bool queue_gpu_validation(Gpu_Batch&& batch, std::vector<uint32_t>&& materials,
                              Gpu_Material_Result::Encoding encoding);
    void validate_gpu_batch(Gpu_Validation_Job&& job, const World_Generator* generator);
    void pump_gpu_worldgen();
    void clear_gpu_worldgen();

    std::mutex m_job_mutex;
    std::condition_variable m_job_available;
    bool m_stop_workers = false;

    // Cold regional cave/hydrology calculations are scheduled as distinct jobs in the same
    // worker pool. Columns waiting for a missing region sit here; only warm columns enter
    // the ordinary generation queue. This prevents all workers from blocking on one future.
    std::unordered_map<int64_t, std::vector<Chunk_Column_Job>> m_region_waiting_columns;
    std::unordered_map<int64_t, uint64_t> m_regions_preparing;
    // Bits scheduled for this region/generation: caves=1, rivers=2. They can build in parallel.
    std::unordered_map<int64_t, uint8_t> m_region_prep_queued_mask;

    // Позиции блоков-источников света (Sun Stone и любой будущий блок с light_emission > 0),
    // сейчас размещённых игроком. Уровень не хранится тут отдельно — при пересчёте читается
    // заново через get_block_world(pos), так что если блок под источником вдруг изменился
    // (не должно происходить штатно, но на всякий случай) — пересчёт сам всё поправит.
    // Хранятся ПО ЧАНКАМ (ключ — координаты чанка, значение — мировые позиции его источников):
    // локальному пересчёту света нужны только источники в окрестности правки, а не весь список мира,
    // и при загрузке чанка список его источников просто заменяется — без поиска дубликатов.
    // Запись удаляется при выгрузке чанка и восстанавливается сканом при следующей загрузке.
    // 32^3 = 32768 voxels: a local uint16 index is sufficient. Storing world
    // ivec3 per glowing lava cell used 12 bytes/source and made Nether seas
    // multiply the memory footprint of every loaded chunk.
    std::unordered_map<glm::ivec3, std::vector<uint16_t>, Chunk_Key_Hash> m_light_sources;
    // Чанки, пришедшие с пустой сеткой блочного света: свет соседей и их собственных источников
    // дотягивается до них одним инкрементальным проходом (relight_block_light_new_chunks).
    std::vector<glm::ivec3> m_chunks_pending_block_light;
    void add_light_source(const glm::ivec3& world_pos);
    void remove_light_source(const glm::ivec3& world_pos);

    // Содержимое блоков-контейнеров (сундук/верстак/печь), см. Block_Entity.h — плоская
    // карта по мировым координатам, а не часть Chunk, потому что таких блоков на весь мир
    // единицы по сравнению с обычными. Загружается целиком в set_world_storage (см. .cpp),
    // сохраняется целиком в save_all() — см. Block_Entity_Store.
    Block_Entity_Map m_block_entities;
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
    Chunk_Coord_Set m_fluid_save_pending;
    std::deque<glm::ivec3> m_fluid_save_queue;
    std::unordered_map<glm::ivec3, uint8_t, Chunk_Key_Hash> m_fluid_light_regions;
    std::deque<glm::ivec3> m_fluid_light_queue;
    // Ставит/связывает/удаляет Block_Entity при постановке/поломке блока-контейнера —
    // вызывается из set_block_world, вынесено отдельно только чтобы не раздувать и без
    // того длинную функцию.
    void sync_block_entity(int wx, int wy, int wz, Block_Types old_type, Block_Types new_type);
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

    void unload_chunk(int cx, int cy, int cz);
    void enqueue_chunk_load(int cx, int cy, int cz);
    void enqueue_chunk_column_load(int cx, int cz, const std::vector<Chunk_Job>& chunks);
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
    bool save_chunk_to_disk(const Chunk& chunk) const;
    void enqueue_mesh_rebuild(int cx, int cy, int cz, bool urgent = false, int lod_stride = 0);
    bool is_chunk_wanted(const glm::ivec3& position) const;
    void start_workers();
    void disk_reader_loop();
    void requeue_generation(const Chunk_Job& job);
    void enqueue_generation_column(Chunk_Column_Job column);
    void schedule_region_preparation_locked(int chunk_x, int chunk_z, uint64_t generation_id,
                                            int priority, int64_t region_key, uint8_t missing_parts);
    // Starts cave/hydrology region work before the player reaches a region boundary.
    // These are background jobs; no chunk worker waits on a cold region future.
    void prewarm_generation_regions_near_player();
    void stop_workers();
    void worker_loop(bool mesh_dedicated = false);

    bool set_light_world(int wx, int wy, int wz, uint8_t level);
    // Локальный пересчёт блочного света после правки блока в world_pos: очищается куб радиуса
    // Config::max_light_level вокруг правки (дальше правка свет изменить не может) и заполняется
    // заново от источников внутри куба и от неизменённых клеток сразу за его границей. Меши
    // пересобираются только у чанков, где свет РЕАЛЬНО поменялся.
    void relight_block_light_near(const glm::ivec3& world_pos);
    // То же для произвольной коробки мировых координат (включительно). Пакетная запись
    // (set_blocks_world_batch) пересчитывает свет один раз на всю коробку дерева.
    void relight_block_light_box(int x0, int y0, int z0, int x1, int y1, int z1);
    // Инкрементальный пересчёт для только что загруженных чанков (m_chunks_pending_block_light):
    // свет только прибавляется, очистка не нужна.
    void relight_block_light_new_chunks(size_t max_chunks = 8);
    // Локальный пересчёт света неба после правки: вертикальная тень пересчитывается только для
    // колонки правки, горизонтальное растекание — в кубе вокруг неё (см. реализацию).
    void refresh_sunlight_height_column(int chunk_x, int chunk_z);
    int sunlight_height_at(int world_x, int world_z);
    void queue_sunlight_rebuild(int chunk_x, int chunk_z);
    void queue_sunlight_edit(int world_x, int world_y, int world_z);
    void process_pending_sky_edits(size_t max_jobs = 1);
    void relight_sky_light_box(int x0, int y0, int z0, int x1, int y1, int z1);
    // Scoped to the given (chunk_x, chunk_z) columns (packed (x<<32)|z) rather than the whole
    // loaded world - see the comment at the implementation and at m_columns_pending_sky_recompute.
    void recompute_sky_lighting(const std::unordered_set<uint64_t>& changed_chunk_columns);

public:
    struct Visual_Block_Light {
        std::array<float,4> center_radius{};    // world xyz, radius
        std::array<float,4> color_intensity{};  // RGB, intensity
    };
    // Select a bounded number of nearest known block emitters; never scan all
    // voxels or all loaded chunks per frame. Baked block-light remains present
    // for emitters not in this camera-local list (including GPU-only chunks).
    std::vector<Visual_Block_Light> collect_visual_block_lights(
        const glm::vec3& eye, size_t max_lights=16) const;
    // Загружен ли чанк (нужен менеджеру посевов: вне загруженной зоны ничего не растёт).
    bool is_chunk_loaded(int cx, int cy, int cz) const;
    // Queue missing regional generation data without blocking the calling thread.
    void request_generation_region(int chunk_x, int chunk_z);

    explicit Chunk_Manager(int load_radius = Config::chunk_load_radius);
    ~Chunk_Manager();

    void set_world_generator(const World_Generator& generator) {
        cancel_all_gpu_promotions();
        if (m_world_generator) m_promotion_tracking_safe=false;
        clear_gpu_worldgen();
        m_world_generator = &generator;
        m_sunlight_heightmap.clear();
        m_columns_pending_sky_recompute.clear();
        m_pending_sky_edits.clear();
    }
    // Генератор мира (для запросов биома, например спавном мобов); nullptr, если не задан.
    const World_Generator* world_generator() const { return m_world_generator; }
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
    int gpu_generation_cpu_radius() const noexcept { return m_gpu_generation_cpu_radius; }
    int get_load_radius() const { return m_load_radius; }
    // Полуширина окна по высоте в чанках (Config::vertical_render_min..max). Меняется из настроек.
    void set_vertical_radius(int half);
    int get_vertical_radius() const { return m_vertical_normal; }

    void load_around(int player_cx, int player_cz);
    void unload_distant(int center_cx, int center_cz, int max_distance);
    void update_player_position(float player_x, float player_y, float player_z);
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
    void set_gpu_generation_producer(int cpu_radius,Gpu_Generation_Producer producer);
    uint64_t claim_gpu_chunk(const glm::ivec3& position, Dimension_Id dimension);
    bool gpu_chunk_claim_current(const glm::ivec3& position,uint64_t claim) const;
    // Bound GPU claim only; the caller pins ownership until confirmed region write/retirement.
    std::shared_ptr<Region_File> gpu_chunk_persistence_region(const glm::ivec3& position,
                                                            Dimension_Id dimension,uint64_t claim) const;
    // Pending claim can be canceled until source admission starts. A bound
    // claim may only be released on failed admission or confirmed retirement.
    bool bind_gpu_chunk_claim(const glm::ivec3& position,Dimension_Id dimension,uint64_t claim);
    bool cancel_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim);
    bool release_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim);
    uint64_t reserve_gpu_chunk_promotion(const glm::ivec3& position, Dimension_Id dimension,
                                         uint64_t claim=0);
    bool cancel_gpu_chunk_promotion(uint64_t ticket);
    // Reconstruct initial lighting for a finalized GPU block/meta snapshot; normal arrival queues rebuild light.
    void prepare_gpu_promotion_lighting(Chunk& chunk);
    Gpu_World_Streaming::Window gpu_world_window() const noexcept {
        return {m_player_chunk.x,m_player_chunk_y,m_player_chunk.y,m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};
    }
    // A failed commit leaves the reservation active for retry/cancellation.
    // `source_current` is evaluated immediately before publication, after the
    // pool allocation. It must be a non-mutating validation of the same source.
    bool commit_gpu_chunk_promotion(uint64_t ticket, std::unique_ptr<Chunk> prepared,
                                    const std::function<bool()>& source_current);
    // Забирает готовые асинхронные пересборки мешей и применяет их к живым чанкам
    // (или тихо отбрасывает результат, если чанк успели выгрузить, пока задача летала).
    // Нужно звать каждый кадр, как и collect_finished_chunks — см. Game.cpp.
    void collect_finished_mesh_jobs();
    void rebuild_dirty_chunks();
    // Only before destroying/replacing this manager: cancel the old dimension's
    // queues and join workers before clearing chunks and their backing pool.
    void prepare_for_reload();
    void clear();
    // Сохраняет все изменённые чанки и сбрасывает индекс region-файла на диск.
    // Зовётся из деструктора (то есть на выходе из игры) и доступна отдельно,
    // если понадобится ручное сохранение мира по кнопке.
    void save_all();

    Chunk* get_chunk(int cx, int cy, int cz);
    const Chunk* get_chunk(int cx, int cy, int cz) const;

    Block_Types get_block_world(int wx, int wy, int wz) const;
    // meta — метаданные нового блока (ориентация/активность, см. Block_Meta); 0 по умолчанию.
    bool set_block_world(int wx, int wy, int wz, Block_Types type, uint8_t meta = 0);
    // Main simulation thread only; generation/streaming workers do not call this listener.
    void set_block_change_listener(std::function<void(glm::ivec3)> listener) {
        m_block_change_listener=std::move(listener);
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
    // 0, если чанк на этой позиции не загружен — свет за пределами загруженного мира просто
    // не считается (в отличие от блоков, для которых есть фолбэк на World_Generator).
    uint8_t get_light_world(int wx, int wy, int wz) const;
    uint8_t get_packed_light_world(int wx, int wy, int wz) const;
    glm::ivec3 get_chunk_coords_for_world(int wx, int wy, int wz) const;

    std::vector<Renderable_Chunk> get_renderable_chunks(
        const Frustum* frustum = nullptr,
        const glm::vec3* camera_position = nullptr,
        int flora_render_distance_chunks = -1,
        bool spectator = false
    );
    const std::vector<Renderable_Chunk>& get_vulkan_resident_chunks();
    void set_vulkan_primary(bool enabled);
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
    struct Furnace_Audio {glm::ivec3 position{};bool completed=false;};
    struct Furnace_Audio_Batch {std::array<Furnace_Audio,8> events{};unsigned count=0;glm::vec3 listener{};};
    void update_block_entities(float delta_time,Furnace_Audio_Batch* audio=nullptr);
    void ensure_hopper(glm::ivec3 pos);
    void update_hoppers(const std::function<bool(glm::ivec3)>& powered,
                        const std::function<bool(glm::ivec3,Block_Entity&)>& collect = {});

    // Один шаг симуляции жидкостей; звать каждый кадр рядом с update_block_entities.
    void update_fluids(float delta_time);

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

    size_t get_loaded_count() const { return m_chunks.size(); }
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
