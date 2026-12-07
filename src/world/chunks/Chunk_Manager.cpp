//
// Created by noktemor on 28.03.2026.
//


#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/ChunkLoadScanBudget.h"
#include "world/chunks/GpuVisualScanPolicy.h"
#include "world/chunks/GpuRegionStreamingOrder.h"
#include "world/chunks/Visual_Render_Distance.h"
#include "world/chunks/Gpu_Visual_Cpu_Retirement.h"
#include "world/chunks/Chunk_Stream_Window.h"
#include "world/chunks/Gpu_World_Distances.h"
#include "world/generation/Gpu_Worldgen.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Sky_Light_Rules.h"
#include "world/structures/Dungeon_Loot.h"
#include "world/structures/Mine_Loot.h"
#include "world/structures/Temple_Loot.h"
#include "world/structures/Ocean_Loot.h"
#include "world/structures/Fortress_Loot.h"
#include "world/structures/Nether_Loot.h"
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
#include "rendering/vulkan/worldgen/VulkanMaterialWorldgen.h"
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#endif
#include "world/crafting/Smelting.h"
#include "world/logic/Hopper_Cooldown.h"
#include "utils/logging/Logger.h"
#include "math/Math_Helpers.h"
#include "rendering/atlas/Texture_Atlas.h"
#include "rendering/Frustum.h"
#include <cmath>
#include <cstddef>
#include <limits>
#include <cstdlib>
#include <string_view>
#include <algorithm>
#include <chrono>
#include <exception>

namespace {
    constexpr size_t max_mesh_jobs_enqueued_per_frame = 16;
    // The vertical-distance setting applies uniformly to every X/Z column.
    // No velocity-dependent Y contraction: flight must not erase mountains.
    // Per-frame streaming remains deliberately shallow. A large request queue does not
    // make chunks appear sooner; it only makes stale work compete with the current view.
    constexpr float kSpeedFullBias = 40.0f;      // блоков/с, при которых смещение к движению максимально
    // Режим захвата области: мир стоит на паузе, поэтому за кадр можно принять на порядок больше.
    constexpr size_t capture_max_finished_chunks_per_frame = 256;
    constexpr size_t capture_max_finished_meshes_per_frame = 128;
    constexpr size_t capture_max_mesh_jobs_enqueued_per_frame = 256;
    constexpr size_t capture_sky_columns_per_frame = 48;
    constexpr double capture_plan_budget_ms = 8.0;

    int floor_div_chunk(int value, int divisor) {
        int q = value / divisor;
        if ((value % divisor != 0) && ((value < 0) != (divisor < 0))) --q;
        return q;
    }

    // Pack signed chunk X/Z coordinates without losing their bit patterns.
    inline uint64_t sunlight_column_key(int cx, int cz) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) |
               static_cast<uint32_t>(cz);
    }

    inline uint64_t sunlight_world_column_key(int wx, int wz) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(wx)) << 32) |
               static_cast<uint32_t>(wz);
    }

    // Compact local light-source coordinates. Works for negative chunk positions
    // because the chunk origin is computed using floor-divided coordinates.
    constexpr uint16_t light_source_index(int lx, int ly, int lz) {
        return static_cast<uint16_t>((ly * Config::chunk_size + lz) * Config::chunk_size + lx);
    }
    inline glm::ivec3 light_source_local(uint16_t index) {
        constexpr int N = Config::chunk_size;
        return {index % N, index / (N * N), (index / N) % N};
    }
    inline glm::ivec3 light_source_world(int cx, int cy, int cz, uint16_t index) {
        const glm::ivec3 local = light_source_local(index);
        return {cx * Config::chunk_size + local.x,
                cy * Config::chunk_height + local.y,
                cz * Config::chunk_size + local.z};
    }

    // Nether occupies Y=[0,127]; End occupies Y=[24,112]. Outside those bounds
    // there are no procedural blocks, but the old loader requested thousands of
    // air-only vertical chunks at larger render distances.
    inline bool dimension_chunk_y_may_contain_terrain(const World_Generator* generator, int cy) {
        if (!generator) return true;
        switch (generator->get_dimension().terrain) {
            case Terrain_Mode::Nether: return cy >= 0 && cy <= 3;
            case Terrain_Mode::End: return cy >= 0 && cy <= 3;
            default: return true;
        }
    }

    int64_t generation_region_key_for_chunk(int cx, int cz) {
        // Cave and river regions are both 256 blocks wide; chunks are 32 blocks wide.
        const int rx = floor_div_chunk(cx, 8);
        const int rz = floor_div_chunk(cz, 8);
        const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(rx)) << 32) |
                                static_cast<uint32_t>(rz);
        return static_cast<int64_t>(packed);
    }

    // Первичный небесный свет нового чанка. Вызывается на воркере, пока чанк принадлежит только ему.
    //
    // Раньше чанк приходил на главный поток с нулевым светом: первый меш рисовался тёмным, свет догонялся
    // отложенным пересчётом колонки (две колонки за кадр, ближайшие первыми) и ещё одной сборкой меша. Пока до
    // чанка не доходила очередь, участок оставался тёмным — появление чанка шло раньше его освещения.
    // Теперь свет приходит вместе с чанком, поэтому первый меш уже освещён, а пересчёт колонки на главном потоке
    // только уточняет его там, где оценка не совпала (см. recompute_sky_lighting).
    //
    // Правило то же, что у recompute_sky_lighting: клетка открыта небу (15), если она выше самого высокого блока
    // колонки, не пропускающего солнце. Высота берётся из генератора (пока чанк с поверхностью не загружен, так
    // делает и главный поток) и из собственной карты высот чанка. known_open_sky — чанк целиком выше рельефа.
    void init_chunk_sky_light(Chunk& chunk, const World_Generator& generator, bool known_open_sky,
                              const int* prepared_terrain_heights = nullptr,
                              std::span<const uint32_t> gpu_sky = {}) {
        OC_ZONE("ChunkWorker::initial skylight");
        const Dimension_Info& dim = generator.get_dimension();
        if (!dim.has_sky_light) return;
        std::array<bool, 6> faces{};
        if (known_open_sky) {
            chunk.set_all_sky_light(15u, faces);
            return;
        }
        const int base_y = chunk.get_chunk_y() * Config::chunk_height;
        const int chunk_top = base_y + Config::chunk_height - 1;
        const int empty_height = Config::world_min_y - 1;
        const int start_x = chunk.get_chunk_x() * Config::chunk_size;
        const int start_z = chunk.get_chunk_z() * Config::chunk_size;
        std::array<uint32_t, Generation_Sky::columns> cutoffs{};
        int min_top = std::numeric_limits<int>::max();
        int max_top = std::numeric_limits<int>::min();
        for (int z = 0; z < Config::chunk_size; ++z) {
            for (int x = 0; x < Config::chunk_size; ++x) {
                int column_top = empty_height;
                if (dim.ground) {
                    // The generated column already contains these exact heights; copying them
                    // through 9 independent Y workers used to repeat thousands of noise calls.
                    const int terrain_height = prepared_terrain_heights
                        ? prepared_terrain_heights[static_cast<size_t>(z) * Config::chunk_size + x]
                        : generator.get_height(start_x + x, start_z + z);
                    column_top = std::clamp(terrain_height, empty_height, Config::world_max_y);
                }
                const int local_top = chunk.get_column_top_opaque(x, z);
                if (local_top >= 0) column_top = std::max(column_top, base_y + local_top);
                cutoffs[static_cast<size_t>(z) * Config::chunk_size + x] = Generation_Sky::cutoff(column_top,base_y,-1);
                min_top = std::min(min_top, column_top);
                max_top = std::max(max_top, column_top);
            }
        }
        // GPU output is advisory until checked against the finalized CPU heightmap.
        // A bad light result must never invalidate correctly generated geometry.
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
        if (!gpu_sky.empty() && !Generation_Sky::matches(gpu_sky, cutoffs)) {
            LOG_WARN("GPU worldgen: direct skylight parity failed, CPU fallback");
            gpu_sky = {};
        }
#endif
        if (min_top >= chunk_top) return;   // весь чанк ниже самой низкой поверхности: свет 0
        if (max_top < base_y) {             // весь чанк выше самой высокой
            chunk.set_all_sky_light(15u, faces);
            return;
        }
        chunk.set_initial_direct_sky(gpu_sky.empty() ? std::span<const uint32_t>(cutoffs) : gpu_sky,
                                     base_y);
        chunk.compact_light();
    }

    // Есть ли ненулевой свет в слое чанка, обращённом к соседу с этой стороны (порядок: -X, +X, -Y, +Y, -Z, +Z).
    // Меш соседа читает именно эти клетки.
    bool light_face_nonzero(const Chunk_Light_Grid& light, int face) {
        if (light.is_uniform()) return light.get(0, 0, 0) != 0;
        const int axis = face >> 1;
        const int fixed = (face & 1) ? Config::chunk_size - 1 : 0;
        for (int a = 0; a < Config::chunk_size; ++a) {
            for (int b = 0; b < Config::chunk_size; ++b) {
                int x = fixed, y = a, z = b;
                if (axis == 1) { x = a; y = fixed; z = b; }
                else if (axis == 2) { x = a; y = b; z = fixed; }
                if (light.get(x, y, z) != 0) return true;
            }
        }
        return false;
    }

    // --- Освещение: общие быстрые примитивы для recompute_lighting и recompute_sky_lighting ---
    //
    // Раньше оба BFS носили в узле очереди только мировые координаты (wx,wy,wz). Чтобы
    // прочитать/записать свет соседа, код КАЖДЫЙ раз проделывал: get_chunk_coords_for_world
    // (три целочисленных деления, Math_Helpers::floor_div) -> Chunk_Manager::get_chunk
    // (поиск в unordered_map<glm::ivec3, ...> — хэш + пробинг) -> вычесть chunk*size, чтобы
    // получить локальные координаты. И так на КАЖДОГО из 6 соседей КАЖДОГО узла очереди —
    // то есть на каждый распространённый воксель до шести обращений к hash-map и восемнадцать
    // делений. Voxel_Cursor ниже хранит уже разложенные (chunk-координаты + локальные
    // координаты + указатель на сам Chunk), а step_cursor двигает его на ±1 по одной оси
    // чистым сложением/вычитанием и лезет в get_chunk (hash-map) ТОЛЬКО когда локальная
    // координата реально вышла за границу чанка. Так как offsets всегда меняют ровно одну
    // ось на ±1, пересечь можно не больше одной границы чанка за шаг. На практике на границу
    // чанка попадает только внешний слой вокселей (6*32*32 из 32768 = ~19%), так что для
    // подавляющего большинства шагов BFS вообще не трогает unordered_map.
    struct Voxel_Cursor {
        int cx, cy, cz;    // координаты чанка
        int lx, ly, lz;    // локальные координаты внутри чанка, [0, chunk_size)/[0, chunk_height)
        Chunk* chunk;      // закэшированный указатель на этот чанк (может быть nullptr)
    };

    inline Voxel_Cursor step_cursor(const Voxel_Cursor& from, int dx, int dy, int dz, Chunk_Manager& mgr) {
        Voxel_Cursor to = from;
        to.lx += dx;
        to.ly += dy;
        to.lz += dz;

        bool crossed = false;
        if (to.lx < 0)                          { to.lx += Config::chunk_size;   --to.cx; crossed = true; }
        else if (to.lx >= Config::chunk_size)   { to.lx -= Config::chunk_size;   ++to.cx; crossed = true; }
        if (to.ly < 0)                          { to.ly += Config::chunk_height; --to.cy; crossed = true; }
        else if (to.ly >= Config::chunk_height) { to.ly -= Config::chunk_height; ++to.cy; crossed = true; }
        if (to.lz < 0)                          { to.lz += Config::chunk_size;   --to.cz; crossed = true; }
        else if (to.lz >= Config::chunk_size)   { to.lz -= Config::chunk_size;   ++to.cz; crossed = true; }

        // Остались в том же чанке — переиспользуем указатель без повторного get_chunk().
        to.chunk = crossed ? mgr.get_chunk(to.cx, to.cy, to.cz) : from.chunk;
        return to;
    }

    // Плоская очередь на замену std::queue<T> (у которого контейнер по умолчанию —
    // std::deque<T>: данные хранятся не одним куском, а цепочкой отдельно аллоцируемых
    // "чанков" фиксированного размера, и каждый push/pop — это лишний уровень косвенности
    // плюс рваная для кэша память). Flat_Queue — один непрерывный std::vector<T> с курсором
    // head: push — обычный push_back, pop — просто ++head, ничего не освобождается и не
    // двигается. Для BFS, который и так идёт "уровень за уровнем" (level неубывающе
    // уменьшается по FIFO), это даёт строго последовательный проход по памяти.
    template <typename T>
    struct Flat_Queue {
        std::vector<T> data;
        size_t head = 0;

        void push(const T& v) { data.push_back(v); }
        const T& front() const { return data[head]; }
        void pop() { ++head; }
        bool empty() const { return head >= data.size(); }
    };

    static constexpr int k_dx6[6] = {1, -1, 0, 0, 0, 0};
    static constexpr int k_dy6[6] = {0, 0, 1, -1, 0, 0};
    static constexpr int k_dz6[6] = {0, 0, 0, 0, 1, -1};
}

namespace { std::atomic<uint64_t> next_chunk_lookup_identity{1}; }

Chunk_Manager::Chunk_Manager(int load_radius)
    : m_chunk_lookup_identity(next_chunk_lookup_identity.fetch_add(1, std::memory_order_relaxed)), m_load_radius(load_radius)
{
    // Слотов хватает на максимальную прорисовку в полном вертикальном окне плюс запас на задачи в
    // полёте и выгрузки. Пул не растёт: при исчерпании загрузка просто откладывается.
    constexpr size_t kPoolHeadroom = 2048;
    const int radius = std::max(load_radius, Config::render_distance_max);
    const size_t side = static_cast<size_t>(2 * radius + 1);
    const size_t capacity = side * side * static_cast<size_t>(2 * (Config::vertical_render_max + 1) + 1) + kPoolHeadroom;
    m_chunk_pool = std::make_unique<Chunk_Slot_Pool>(capacity);
    m_chunk_io = std::make_unique<Chunk_IO>();

    // auto (default): adaptively switch off if GPU compute steals render time.
    // OPTICRAFT_GPU_WORLDGEN=off / force for A/B measurements.
    if (const char* mode = std::getenv("OPTICRAFT_GPU_WORLDGEN")) {
        const std::string setting(mode);
        m_gpu_disabled.store(setting == "off" || setting == "0");
        m_gpu_force = setting == "force" || setting == "1";
    }
    start_workers();
}

Chunk_Manager::~Chunk_Manager() {
    stop_workers();
    clear_gpu_worldgen();
    // Воркеры уже остановлены, поэтому m_chunks трогает только этот поток.
    save_all();
}

void Chunk_Manager::save_all() {
    m_chunks.for_each([this](const glm::ivec3&, const Chunk_Ptr& chunk) {
        if (!save_chunk_to_disk(*chunk)) {
            LOG_ERROR("Chunk_Manager::save_all: не удалось поставить чанк на сохранение");
        }
    });
    // Дожидаемся не просто опустошения очереди, а завершения последней записи и её индекса.
    // Только после этого сбрасываем Region_File на диск.
    m_chunk_io->drain();
    m_world_file.flush_chunks(m_generation_folder);
    snapshot_hopper_cooldowns();
    Block_Entity_Store::save(get_block_entities_path(), m_block_entities);
}

void Chunk_Manager::snapshot_hopper_cooldowns() {
    // Only at save/switch: never scan all block entities during an active tick.
    for (auto& [pos, entity] : m_block_entities) {
        if (entity.type != Block_Entity_Type::Hopper) continue;
        const std::array<int,3> key{pos.x,pos.y,pos.z};
        const auto ready = m_hopper_ready.find(key);
        entity.hopper_cooldown_ticks = ready == m_hopper_ready.end() ? 0 :
            Hopper_Cooldown::remaining(ready->second,
                m_hopper_paused_at.contains(key) ? m_hopper_paused_at.at(key) : m_hopper_step);
    }
}

void Chunk_Manager::restore_hopper_cooldowns() {
    m_hoppers.clear();
    m_hoppers_resident.clear();
    m_hopper_step = 0;
    m_hopper_ready.clear();
    m_hopper_paused_at.clear();
    for (const auto& [pos, entity] : m_block_entities) {
        if (entity.type != Block_Entity_Type::Hopper) continue;
        const std::array<int,3> key{pos.x,pos.y,pos.z};
        m_hoppers.insert(key);
        const auto chunk = get_chunk_coords_for_world(pos.x, pos.y, pos.z);
        const bool resident = is_chunk_loaded(chunk.x, chunk.y, chunk.z) &&
                              get_block_world(pos.x, pos.y, pos.z) == Block_Types::Hopper;
        if (resident) m_hoppers_resident.insert(key);
        if (entity.hopper_cooldown_ticks != 0) {
            m_hopper_ready.emplace(key, Hopper_Cooldown::deadline(0, entity.hopper_cooldown_ticks));
            if (!resident) m_hopper_paused_at.emplace(key, 0);
        }
    }
}

void Chunk_Manager::set_hopper_chunk_active(int cx, int cy, int cz, bool active) {
    // Chunk transitions are relatively rare. Search only the x-range in the
    // ordered hopper index; no scan of all hoppers on a simulation tick.
    const int x_begin = cx * 32, x_end = x_begin + 32;
    const int y_begin = cy * 32, y_end = y_begin + 32;
    const int z_begin = cz * 32, z_end = z_begin + 32;
    // The order across chunks follows their arrival to the resident world.
    // On a chunk reload, use deterministic positional hash order rather than
    // global coordinate order. Exact Java map collision order is still pending.
    std::vector<Hopper_Schedule::Key> reloaded;
    auto it = m_hoppers.lower_bound({x_begin, std::numeric_limits<int>::min(),
                                    std::numeric_limits<int>::min()});
    while (it != m_hoppers.end() && (*it)[0] < x_end) {
        const auto key = *it++;
        if (key[1] < y_begin || key[1] >= y_end || key[2] < z_begin || key[2] >= z_end) continue;
        if (active && get_block_world(key[0], key[1], key[2]) == Block_Types::Hopper)
            reloaded.push_back(key);
        else m_hoppers_resident.erase(key);
        auto deadline = m_hopper_ready.find(key);
        if (deadline == m_hopper_ready.end()) continue;
        if (!active) {
            // Do not overwrite an earlier pause on repeated unloads.
            m_hopper_paused_at.try_emplace(key, m_hopper_step);
        } else if (auto paused = m_hopper_paused_at.find(key); paused != m_hopper_paused_at.end()) {
            deadline->second = Hopper_Cooldown::resume_after_unload(
                deadline->second, paused->second, m_hopper_step);
            m_hopper_paused_at.erase(paused);
        }
    }
    if (active) {
        std::sort(reloaded.begin(), reloaded.end(), [](const auto& a, const auto& b) {
            const auto ah = Hopper_Schedule::reload_bucket(a);
            const auto bh = Hopper_Schedule::reload_bucket(b);
            return ah == bh ? a < b : ah > bh;
        });
        for (const auto& key : reloaded) m_hoppers_resident.insert(key);
    }
}

void Chunk_Manager::set_world_storage(const World_File& world_file, const std::string& generation_folder) {
    cancel_all_gpu_promotions();
    if (m_promotion_storage_bound) m_promotion_tracking_safe=false;
    m_promotion_storage_bound=true;
    // Пресет генерации реально меняется (см. Game::switch_generation_type) — сохраняем
    // содержимое контейнеров ПРЕДЫДУЩЕГО пресета, прежде чем переключиться на новый набор,
    // иначе то, что игрок успел положить в сундук, молча терялось бы при возврате назад.
    if (!m_generation_folder.empty() && m_generation_folder != generation_folder) {
        snapshot_hopper_cooldowns();
        Block_Entity_Store::save(get_block_entities_path(), m_block_entities);
    }

    m_world_file = world_file;
    m_generation_folder = generation_folder;

    Block_Entity_Store::load(get_block_entities_path(), m_block_entities);
    restore_hopper_cooldowns();
}

std::filesystem::path Chunk_Manager::get_block_entities_path() const {
    std::filesystem::path dir = m_world_file.get_path();
    dir.remove_filename();
    return dir / ("block_entities_" + m_generation_folder + ".json");
}

Block_Entity* Chunk_Manager::get_block_entity(int wx, int wy, int wz) {
    const auto key=glm::ivec3{wx,wy,wz};
    if (const auto it=m_block_entities.find(key);it!=m_block_entities.end())return &it->second;
    // Генерация пишет блоки непосредственно в Chunk_Block_Grid. Не создаём
    // Block_Entity для каждого такого сундука при генерации: инициализируем
    // только подтверждённый сундук подземелья или шахты при первом обращении.
    if(!m_world_generator)return nullptr;
    const auto c=get_chunk_coords_for_world(wx,wy,wz);
    if(!is_chunk_loaded(c.x,c.y,c.z) || get_block_world(wx,wy,wz)!=Block_Types::Chest)return nullptr;
    // Placement order is dungeon -> mine -> temple. The most recently
    // generated structure takes precedence if rare site footprints overlap.
    const bool nether=m_world_generator->nether_chest_at(wx,wy,wz);
    const bool fortress=!nether && m_world_generator->fortress_chest_at(wx,wy,wz);
    const bool ocean=!fortress && m_world_generator->ocean_chest_at(wx,wy,wz);
    const bool temple=!fortress && !ocean && m_world_generator->temple_chest_at(wx,wy,wz);
    const bool mine=!fortress && !ocean && !temple && m_world_generator->mine_chest_at(wx,wy,wz);
    const bool dungeon=!fortress && !ocean && !temple && !mine && m_world_generator->dungeon_chest_at(wx,wy,wz);
    if(!dungeon && !mine && !temple && !ocean && !fortress && !nether)return nullptr;
    sync_block_entity(wx,wy,wz,Block_Types::Air,Block_Types::Chest);
    if(auto* chest=get_block_entity(wx,wy,wz)) {
        if(nether)Nether_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(fortress)Fortress_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(ocean)Ocean_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(temple)Temple_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(mine)Mine_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        else Dungeon_Loot::fill(*chest,m_world_generator->get_seed(),wx,wy,wz);
        return chest;
    }
    return nullptr;
}

const Block_Entity* Chunk_Manager::get_block_entity(int wx, int wy, int wz) const {
    const auto it = m_block_entities.find(glm::ivec3{wx, wy, wz});
    return it == m_block_entities.end() ? nullptr : &it->second;
}

Block_Entity* Chunk_Manager::get_paired_block_entity(int wx, int wy, int wz) {
    Block_Entity* entity = get_block_entity(wx, wy, wz);
    if (!entity || !entity->has_pair()) return nullptr;
    return get_block_entity(wx + entity->paired_dx, wy, wz + entity->paired_dz);
}

void Chunk_Manager::sync_block_entity(int wx, int wy, int wz, Block_Types old_type, Block_Types new_type) {
    const glm::ivec3 world_pos{wx, wy, wz};
    const Block_Entity_Type old_entity_type = block_entity_type_for(old_type);
    const Block_Entity_Type new_entity_type = block_entity_type_for(new_type);

    if (old_entity_type == new_entity_type) {
        return; // сняли и тут же поставили тот же тип контейнера (или вообще не менялось) — не трогаем содержимое
    }

    if (old_entity_type != Block_Entity_Type::None) {
        // Блок-контейнер сломан/заменён на что-то другое — если он был половиной двойного
        // сундука, сперва разрываем связь со второй половиной, чтобы она не ссылалась в
        // никуда, иначе get_paired_block_entity молча начал бы читать чужую позицию.
        const auto it = m_block_entities.find(world_pos);
        if (it != m_block_entities.end() && it->second.has_pair()) {
            const glm::ivec3 pair_pos{wx + it->second.paired_dx, wy, wz + it->second.paired_dz};
            const auto pair_it = m_block_entities.find(pair_pos);
            if (pair_it != m_block_entities.end()) {
                pair_it->second.paired_dx = 0;
                pair_it->second.paired_dz = 0;
            }
        }
        // Содержимое здесь только стирается вместе с блоком: выбросить его на землю должен
        // тот, кто ломает блок (Block_Interaction забирает слоты ДО set_block_world и передаёт
        // их в Dropped_Item_Manager::spawn_block_drops).
        m_block_entities.erase(world_pos);
        if(old_entity_type==Block_Entity_Type::Hopper){m_hoppers.erase({wx,wy,wz});m_hoppers_resident.erase({wx,wy,wz});m_hopper_ready.erase({wx,wy,wz});m_hopper_paused_at.erase({wx,wy,wz});}
    }

    if (new_entity_type != Block_Entity_Type::None) {
        Block_Entity entity = Block_Entity::make(new_entity_type);

        // Сундук впритык к другому одиночному сундуку на той же высоте объединяется в
        // двойной — как в Minecraft. Проверяем только 4 горизонтальных соседа, только
        // если это сундук, и только если сосед ещё НЕ связан с кем-то третьим (иначе
        // получилась бы тройная цепочка, которой Minecraft не поддерживает, и мы тоже нет).
        if (new_entity_type == Block_Entity_Type::Chest) {
            static constexpr int k_dx4[4] = {1, -1, 0, 0};
            static constexpr int k_dz4[4] = {0, 0, 1, -1};
            for (int i = 0; i < 4; ++i) {
                const int nx = wx + k_dx4[i];
                const int nz = wz + k_dz4[i];
                const auto neighbor_it = m_block_entities.find(glm::ivec3{nx, wy, nz});
                if (neighbor_it == m_block_entities.end()) continue;
                if (neighbor_it->second.type != Block_Entity_Type::Chest) continue;
                if (neighbor_it->second.has_pair()) continue;

                entity.paired_dx = static_cast<int8_t>(k_dx4[i]);
                entity.paired_dz = static_cast<int8_t>(k_dz4[i]);
                neighbor_it->second.paired_dx = static_cast<int8_t>(-k_dx4[i]);
                neighbor_it->second.paired_dz = static_cast<int8_t>(-k_dz4[i]);
                break;
            }
        }

        m_block_entities[world_pos] = std::move(entity);
        if(new_entity_type==Block_Entity_Type::Hopper){m_hoppers.insert({wx,wy,wz});m_hoppers_resident.insert({wx,wy,wz});}
    }
}

void Chunk_Manager::update_fluids(float delta_time) {
    OC_ZONE("ChunkMgr::update_fluids");
    m_processing_fluid_ticks = true;
    m_fluids.update(*this, delta_time);
    m_processing_fluid_ticks = false;

    // Save at most 8 changed chunks per frame. Repeated flowing updates in the
    // same chunk are merged; the final state is always saved on unload/save_all.
    for (int n = 0; n < 8 && !m_fluid_save_queue.empty(); ++n) {
        const glm::ivec3 key = m_fluid_save_queue.front();
        m_fluid_save_queue.pop_front();
        m_fluid_save_pending.erase(key.x, key.y, key.z);
        if (const Chunk* chunk = get_chunk(key.x, key.y, key.z)) {
            if (!save_chunk_to_disk(*chunk)) {
                LOG_ERROR("Chunk_Manager: fluid batch write failed");
            }
        }
    }

    // No unbounded synchronous lighting recalculation inside a fluid tick.
    // Tile granularity deduplicates neighbouring updates from one lava front.
    constexpr int tile = 4;
    for (int n = 0; n < 2 && !m_fluid_light_queue.empty(); ++n) {
        const glm::ivec3 key = m_fluid_light_queue.front();
        m_fluid_light_queue.pop_front();
        const auto it = m_fluid_light_regions.find(key);
        if (it == m_fluid_light_regions.end()) continue;
        const int r = it->second;
        m_fluid_light_regions.erase(it);
        const glm::ivec3 lo = key * tile;
        relight_block_light_box(lo.x - r, std::max(Config::world_min_y, lo.y - r), lo.z - r,
                                lo.x + tile - 1 + r, std::min(Config::world_max_y, lo.y + tile - 1 + r),
                                lo.z + tile - 1 + r);
    }
    OC_PLOT("Fluid light regions pending", m_fluid_light_regions.size());
    OC_PLOT("Fluid save chunks pending", m_fluid_save_queue.size());
    OC_PLOT("Resident chunks", m_chunks.size());
    OC_PLOT("Chunk generation in-flight", m_requested_chunks.size());
    OC_PLOT("Emissive source chunks", m_light_sources.size());
    OC_PLOT("Fluid pending cells", m_fluids.pending_count());
}

#include "world/crafting/Infusion.h"
#include "world/logic/Hopper.h"
#include "world/logic/Hopper_Schedule.h"

void Chunk_Manager::ensure_hopper(glm::ivec3 p) {
    const auto c=get_chunk_coords_for_world(p.x,p.y,p.z);
    if(!is_chunk_loaded(c.x,c.y,c.z)||get_block_world(p.x,p.y,p.z)!=Block_Types::Hopper)return;
    if(!get_block_entity(p.x,p.y,p.z))sync_block_entity(p.x,p.y,p.z,Block_Types::Air,Block_Types::Hopper);
}

void Chunk_Manager::update_hoppers(const std::function<bool(glm::ivec3)>& powered,const std::function<bool(glm::ivec3,Block_Entity&)>& collect) {
    OC_ZONE("ChunkMgr::hoppers");
    ++m_hopper_step;
    if(m_hoppers_resident.empty())return;
    const auto loaded=[this](glm::ivec3 p){
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
        const auto c=get_chunk_coords_for_world(p.x,p.y,p.z);return is_chunk_loaded(c.x,c.y,c.z);
    };
    const auto entity_at=[&](glm::ivec3 p)->Block_Entity*{
        if(!loaded(p))return nullptr;
        auto* e=get_block_entity(p.x,p.y,p.z);
        return e&&block_entity_type_for(get_block_world(p.x,p.y,p.z))==e->type?e:nullptr;
    };
    const auto paired=[&](glm::ivec3 p,Block_Entity& e)->Block_Entity*{
        if(e.type!=Block_Entity_Type::Chest||!e.has_pair())return nullptr;
        auto* other=entity_at(p+glm::ivec3(e.paired_dx,0,e.paired_dz));
        return other&&other->type==e.type&&other->paired_dx==-e.paired_dx&&other->paired_dz==-e.paired_dz?other:nullptr;
    };
    const auto& recipes=Smelting_Registry::get_instance();
    // Every resident hopper receives one update on its actual game tick.
    // The old 128-per-tick round-robin silently stretched 8gt cooldowns as
    // soon as a warehouse exceeded 128 hoppers, breaking item sorters.
    m_hoppers_resident.tick(m_hopper_step,[&](const auto& k){
        // Cooldown lookup is cheaper than loading the chunk and evaluating its
        // full copper power network. Defer those only until the deadline.
        if(const auto ready=m_hopper_ready.find(k);
           ready!=m_hopper_ready.end()&&ready->second>m_hopper_step)return;
        const glm::ivec3 p{k[0],k[1],k[2]};
        auto* h=entity_at(p);
        if(!h||h->type!=Block_Entity_Type::Hopper||powered(p))return;
        bool moved=false;
        const auto d=Hopper::offset(get_block_meta_world(p.x,p.y,p.z));
        const auto target=p+d,above=p+glm::ivec3(0,1,0);
        if(auto* dst=entity_at(target)){
            const bool empty=std::all_of(dst->slots.begin(),dst->slots.end(),[](const auto& s){return s.is_empty();});
            moved=Hopper::push(*h,*dst,d.y==-1,recipes);
            if(moved&&empty&&dst->type==Block_Entity_Type::Hopper){
                const Hopper_Schedule::Key receiver{target.x,target.y,target.z};
                auto& ready=m_hopper_ready[receiver];
                // The receiver may be anywhere in the visit order, including
                // another chunk. Only its actual visit in THIS tick matters.
                Hopper_Schedule::reset_empty_receiver_deadline(
                    m_hoppers_resident,receiver,m_hopper_step,ready);
            }
            if(!moved)if(auto* other=paired(target,*dst))moved=Hopper::push(*h,*other,d.y==-1,recipes);
        }
        if(auto* src=entity_at(above)){
            bool pulled=Hopper::pull(*src,*h);if(!pulled)if(auto* other=paired(above,*src))pulled=Hopper::pull(*other,*h);
            moved|=pulled;
        }else if(collect&&loaded(above)&&!get_block_props(get_block_world(above.x,above.y,above.z)).is_solid)moved|=collect(p,*h);
        if(moved)m_hopper_ready[k]=m_hopper_step+Hopper_Cooldown::transfer_ticks;
    });
}


void Chunk_Manager::update_block_entities(float delta_time,Furnace_Audio_Batch* audio) {
    auto emit=[&](glm::ivec3 pos,bool completed){if(!audio||audio->count>=audio->events.size())return;auto d=glm::vec3(pos)+glm::vec3(.5f)-audio->listener;if(glm::dot(d,d)<=48.f*48.f)audio->events[audio->count++]={pos,completed};};
    OC_ZONE("ChunkMgr::update_block_entities");
    const Smelting_Registry& smelting = Smelting_Registry::get_instance();
    constexpr int k_max_stack = 64;

    for (auto& [pos, entity] : m_block_entities) {
        if (entity.type != Block_Entity_Type::Furnace && entity.type != Block_Entity_Type::Infusion_Station) continue;

        const glm::ivec3 chunk = get_chunk_coords_for_world(pos.x, pos.y, pos.z);
        if (!is_chunk_loaded(chunk.x, chunk.y, chunk.z)) continue;

        if(entity.type==Block_Entity_Type::Infusion_Station){if(Infusion::tick(entity,delta_time))emit(pos,true);continue;}
        Item_Stack& input = entity.slots[Block_Entity_Slots::furnace_input];
        Item_Stack& fuel = entity.slots[Block_Entity_Slots::furnace_fuel];
        Item_Stack& output = entity.slots[Block_Entity_Slots::furnace_output];

        const Smelting_Recipe* recipe = input.is_empty() ? nullptr : smelting.find(input.type);
        const bool can_smelt = recipe &&
            (output.is_empty() ||
             (output.type == recipe->output && output.count + recipe->output_count <= k_max_stack));

        // Топливо сгорает только когда есть что жарить — как в Minecraft, пустая печь не тратит уголь.
        if (!entity.is_burning() && can_smelt && !fuel.is_empty()) {
            const float fuel_time = smelting.get_fuel_time(fuel.type);
            if (fuel_time > 0.0f) {
                emit(pos,false);
                entity.burn_time_left = fuel_time;
                entity.burn_time_total = fuel_time;
                fuel.count -= 1;
                if (fuel.count <= 0) fuel = Item_Stack{};
            }
        }

        if (entity.is_burning()) {
            entity.burn_time_left = std::max(0.0f, entity.burn_time_left - delta_time);
            if (can_smelt) {
                entity.cook_progress += delta_time;
                if (entity.cook_progress >= recipe->time_seconds) {
                    emit(pos,true);
                    entity.cook_progress = 0.0f;
                    if (output.is_empty()) {
                        output = Item_Stack{recipe->output, recipe->output_count};
                    } else {
                        output.count += recipe->output_count;
                    }
                    input.count -= 1;
                    if (input.count <= 0) input = Item_Stack{};
                }
            } else {
                entity.cook_progress = 0.0f;
            }
        } else if (entity.cook_progress > 0.0f) {
            // Печь погасла или вход убрали — прожарка остывает вдвое быстрее, чем росла.
            entity.cook_progress = std::max(0.0f, entity.cook_progress - delta_time * 2.0f);
        }

        if (!entity.is_burning()) entity.burn_time_total = 0.0f;

        // Активная текстура печи: бит "активен" в метаданных блока следует за горением.
        // Пишем только при смене — set_block_meta_world перестраивает меш чанка.
        const uint8_t meta = get_block_meta_world(pos.x, pos.y, pos.z);
        const bool active_now = (meta & Block_Meta::active_bit) != 0;
        if (active_now != entity.is_burning()) {
            const uint8_t new_meta = entity.is_burning()
                ? static_cast<uint8_t>(meta | Block_Meta::active_bit)
                : static_cast<uint8_t>(meta & ~Block_Meta::active_bit);
            set_block_meta_world(pos.x, pos.y, pos.z, new_meta);
        }
    }
}

void Chunk_Manager::start_workers() {
    const unsigned int hardware_threads = std::thread::hardware_concurrency();
    // Часть логических ядер оставляем главному потоку, GL-драйверу и новому пулу
    // подготовки кадров в Renderer. Это ограничивает суммарную конкуренцию двух пулов.
    const unsigned int available_workers = hardware_threads > 4 ? hardware_threads - 4 : 1u;
    // Мешинг — короткая задача; больше потоков = меньше пинг-вон на загрузку
    // нового мира. Генерация остаётся на 4-6 (ограничено снизу).
    const unsigned int worker_count = std::max(2u, std::min(16u, available_workers));

    m_workers.reserve(worker_count);
    m_disk_reader = std::thread(&Chunk_Manager::disk_reader_loop, this);

    // Reserve mesh capacity instead of letting long column/region jobs occupy every
    // worker. General workers still prefer queued meshes, while dedicated workers
    // never leave the mesh queue for generation or regional prewarm work.
    const unsigned int dedicated_mesh_workers = worker_count >= 8 ? 4u : (worker_count >= 4 ? 2u : 1u);
    const unsigned int general_workers = worker_count - dedicated_mesh_workers;
    for (unsigned int i = 0; i < general_workers; ++i) {
        m_workers.emplace_back(&Chunk_Manager::worker_loop, this, false);
    }
    for (unsigned int i = 0; i < dedicated_mesh_workers; ++i) {
        m_workers.emplace_back(&Chunk_Manager::worker_loop, this, true);
    }
}

void Chunk_Manager::stop_workers() {
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        m_stop_workers = true;
        m_gpu_inflight.fetch_sub(m_gpu_validation_pending.size());
        m_gpu_validation_pending.clear();
        m_pending_jobs.clear();
        m_pending_region_prep_jobs.clear();
        m_pending_job_count.store(0);
        m_pending_mesh_jobs.clear();
        m_pending_mesh_count.store(0);
        m_pending_disk_reads.clear();
        m_region_waiting_columns.clear();
        m_regions_preparing.clear();
        m_region_prep_queued_mask.clear();
    }
    m_job_available.notify_all();

    for (auto& worker : m_workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    m_workers.clear();
    if (m_disk_reader.joinable()) {
        m_disk_reader.join();
    }
}

void Chunk_Manager::requeue_generation(const Chunk_Job& job) {
    Chunk_Column_Job column;
    column.chunk_x = job.position.x;
    column.chunk_z = job.position.z;
    column.generation_id = job.generation_id;
    column.priority = job.priority;
    column.chunks.push_back(job);
    enqueue_generation_column(std::move(column));
}

void Chunk_Manager::enqueue_generation_column(Chunk_Column_Job column) {
    if (column.chunks.empty()) return;
    const World_Generator* generator = m_world_generator;
    const uint8_t missing_parts = generator
        ? generator->generation_region_missing_parts_for_chunk(column.chunk_x, column.chunk_z) : 0;
    const int64_t key = generation_region_key_for_chunk(column.chunk_x, column.chunk_z);
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if (m_stop_workers || column.generation_id != m_generation_id) return;
        const int priority = column.priority == std::numeric_limits<int>::max()
            ? 0 : column.priority;
        if (missing_parts == 0) {
            m_pending_jobs.push(Generation_Job{std::move(column)}, priority);
            m_pending_job_count.fetch_add(1);
            wake = true;
        } else {
            const uint64_t generation = column.generation_id;
            m_region_waiting_columns[key].push_back(std::move(column));
            schedule_region_preparation_locked(
                m_region_waiting_columns[key].front().chunk_x,
                m_region_waiting_columns[key].front().chunk_z,
                generation, priority, key, missing_parts);
            wake = true;
        }
    }
    if (wake) wake_workers();
}

// Caller holds m_job_mutex. Each regional subsystem is prepared by a separate task so
// cave carving and hydrology can occupy different workers at the same time.
void Chunk_Manager::schedule_region_preparation_locked(int chunk_x, int chunk_z,
        uint64_t generation_id, int priority, int64_t region_key, uint8_t missing_parts) {
    if (missing_parts == 0 || m_stop_workers || generation_id != m_generation_id) return;
    const auto active = m_regions_preparing.find(region_key);
    if (active == m_regions_preparing.end() || active->second != generation_id) {
        m_regions_preparing[region_key] = generation_id;
        m_region_prep_queued_mask[region_key] = 0;
    }
    uint8_t& queued_mask = m_region_prep_queued_mask[region_key];
    for (const uint8_t part : {World_Generator::kRegionPartCaves,
                               World_Generator::kRegionPartRivers}) {
        if ((missing_parts & part) == 0 || (queued_mask & part) != 0) continue;
        Region_Prep_Job prep{chunk_x, chunk_z, generation_id, priority, region_key, part};
        const auto position = std::upper_bound(m_pending_region_prep_jobs.begin(),
            m_pending_region_prep_jobs.end(), prep.priority,
            [](int wanted_priority, const Region_Prep_Job& queued) {
                return wanted_priority < queued.priority;
            });
        m_pending_region_prep_jobs.insert(position, prep);
        queued_mask |= part;
    }
}

void Chunk_Manager::prewarm_generation_regions_near_player() {
    OC_ZONE("ChunkMgr::prewarm_generation_regions_near_player");
    if (!m_world_generator || m_player_chunk.x == std::numeric_limits<int>::min()) return;

    // The region lattice is 256 blocks = 8 chunks. Prepare the player's current region
    // first, then start the next region while still several chunks away from its boundary.
    // That lead time is intentional: a river region is much more expensive than filling a
    // 32x32x32 chunk, and should be built concurrently with work for the current region.
    const int rx = floor_div_chunk(m_player_chunk.x, 8);
    const int rz = floor_div_chunk(m_player_chunk.y, 8);
    std::vector<std::pair<int, int>> targets;
    targets.reserve(4);
    targets.emplace_back(rx, rz);

    const int local_x = m_player_chunk.x - rx * 8;
    const int local_z = m_player_chunk.y - rz * 8;
    int step_x = 0;
    int step_z = 0;
    constexpr float kMinLookaheadSpeed = 1.0f;
    if (std::abs(m_player_velocity.x) >= kMinLookaheadSpeed) {
        if (m_player_velocity.x > 0.0f && local_x >= 3) step_x = 1;
        else if (m_player_velocity.x < 0.0f && local_x <= 4) step_x = -1;
    }
    if (std::abs(m_player_velocity.z) >= kMinLookaheadSpeed) {
        if (m_player_velocity.z > 0.0f && local_z >= 3) step_z = 1;
        else if (m_player_velocity.z < 0.0f && local_z <= 4) step_z = -1;
    }
    if (step_x != 0) targets.emplace_back(rx + step_x, rz);
    if (step_z != 0) targets.emplace_back(rx, rz + step_z);
    if (step_x != 0 && step_z != 0) targets.emplace_back(rx + step_x, rz + step_z);

    // Remove duplicate region coordinates (the current region may overlap with no lookahead,
    // but this also keeps the helper safe if thresholds are changed in the future).
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    const int current_rx = rx;
    const int current_rz = rz;
    bool wake = false;
    for (const auto& [target_rx, target_rz] : targets) {
        // Probe outside m_job_mutex: the generator's readiness query only inspects its cache.
        const int sample_cx = target_rx * 8 + 4;
        const int sample_cz = target_rz * 8 + 4;
        const uint8_t missing = m_world_generator->generation_region_missing_parts_for_chunk(
            sample_cx, sample_cz);
        if (missing == 0) continue;
        const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(target_rx)) << 32) |
                                static_cast<uint32_t>(target_rz);
        const int priority = (target_rx == current_rx && target_rz == current_rz) ? -4096 : -2048;
        {
            std::lock_guard<std::mutex> lock(m_job_mutex);
            if (m_stop_workers || m_generation_id == 0) continue;
            schedule_region_preparation_locked(sample_cx, sample_cz, m_generation_id,
                priority, static_cast<int64_t>(packed), missing);
        }
        wake = true;
    }
    if (wake) wake_workers();
}

void Chunk_Manager::request_generation_region(int chunk_x, int chunk_z) {
    if (!m_world_generator) return;
    const uint8_t missing = m_world_generator->generation_region_missing_parts_for_chunk(chunk_x, chunk_z);
    if (!missing) return;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if (m_stop_workers || m_generation_id == 0) return;
        schedule_region_preparation_locked(chunk_x, chunk_z, m_generation_id, 0,
                                          generation_region_key_for_chunk(chunk_x, chunk_z), missing);
    }
    wake_workers();
}

void Chunk_Manager::wake_workers() {
    // Будим только если кто-то реально спит: иначе производитель не трогает мьютекс вовсе.
    // Порядок seq_cst: либо спящий увидит новую задачу в предикате, либо мы увидим его в m_sleepers.
    if (m_sleepers.load() > 0) {
        { std::lock_guard<std::mutex> lock(m_job_mutex); }
        m_job_available.notify_all();
    }
}

bool Chunk_Manager::try_submit_gpu_column(Gpu_Batch&& batch, const World_Generator& generator) {
    if ((m_vulkan_primary_worker.load(std::memory_order_relaxed) && !m_vk_worldgen_ready.load(std::memory_order_relaxed)) ||
        m_gpu_disabled.load(std::memory_order_relaxed) ||
        !batch.prepared || batch.builds.empty()) return false;
    const int px = m_gpu_player_x.load(std::memory_order_relaxed);
    const int pz = m_gpu_player_z.load(std::memory_order_relaxed);
    const auto& position = batch.builds.front().job.position;
    if (px == std::numeric_limits<int>::min() ||
        std::max(std::abs(position.x - px), std::abs(position.z - pz)) < 8)
        return false;
    // Too few surviving Y levels generally means the dispatch/readback is not worth it.
    if (batch.builds.size() < 2 || m_gpu_inflight.load() >= 2) return false;
    // Build immutable dispatch input on the generation worker, never under the queue lock.
    // Backend changes between preparation and dispatch are handled by CPU fallback.
    OC_ZONE("ChunkWorker::pack GPU worldgen");
    auto input = std::make_unique<Gpu_Column_Input>();
    input->vulkan = m_vulkan_primary_worker.load(std::memory_order_relaxed);
    if (!generator.extract_gpu_material_columns(batch.prepared, input->columns,
            input->ys, batch.gpu_indices, input->cx, input->cz)) return false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (input->vulkan) {
        const char* base_mode = std::getenv("OPTICRAFT_VULKAN_BASE_WORLDGEN");
        if (!base_mode || std::string_view(base_mode) != "0")
            batch.gpu_base_voxels = generator.extract_gpu_base_region(
                batch.prepared, batch.gpu_indices, input->columns, input->region);
    }
#endif
    std::scoped_lock lock(m_job_mutex, m_gpu_queue_mutex);
    if (m_stop_workers || batch.generation_id != m_generation_id ||
        (m_vulkan_primary_worker.load() && !m_vk_worldgen_ready.load()) ||
        m_gpu_disabled.load() || m_gpu_inflight.load() >= 2) return false;
    batch.input = std::move(input);
    m_gpu_pending.emplace_back(std::move(batch));
    m_gpu_inflight.fetch_add(1);
    return true;
}

void Chunk_Manager::publish_gpu_batch(Gpu_Batch&& batch) {
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        publish_gpu_batch_locked(std::move(batch));
    }
    wake_workers();
}

void Chunk_Manager::publish_gpu_batch_locked(Gpu_Batch&& batch) {
    if (m_stop_workers || batch.generation_id != m_generation_id) return;
    for (Chunk_Build_Job& build : batch.builds) {
        if (!build.chunk || !build.prepared) continue;
        const int priority = build.job.priority;
        m_pending_jobs.push(Generation_Job{std::move(build)}, priority);
        m_pending_job_count.fetch_add(1);
    }
}

bool Chunk_Manager::queue_gpu_validation(Gpu_Batch&& batch, std::vector<uint32_t>&& materials,
                                         Gpu_Material_Result::Encoding encoding) {
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if (m_stop_workers || batch.generation_id != m_generation_id) return false;
        m_gpu_validation_pending.push_back({std::move(batch), std::move(materials),
                                            encoding, m_gpu_validation_epoch});
    }
    wake_workers();
    return true;
}

void Chunk_Manager::validate_gpu_batch(Gpu_Validation_Job&& job, const World_Generator* generator) {
    OC_ZONE("ChunkWorker::validate GPU worldgen");
    // No other build for this prepared column is queued until validation finishes.
    const bool overlay_phase = bool(job.batch.overlay);
    bool accepted = false;
    if (overlay_phase) {
        uint64_t edits=0;
        accepted=job.batch.overlay->verify(job.materials,edits);
        if (accepted) {
            for (auto& build : job.batch.builds) {
                if (build.prepared_index != job.batch.overlay->level) continue;
                if (!job.batch.overlay->sky_input.empty()) {
                    const size_t lightWords=job.batch.overlay->light_words();
                    build.overlay_sky.assign(job.materials.end()-lightWords,job.materials.end());
                    job.materials.resize(job.materials.size()-lightWords);
                }
                build.overlay_result=std::move(job.materials);
                build.overlay_edits=edits;
                build.overlay_reference=job.batch.overlay_reference;
                break;
            }
        }
        job.batch.overlay.reset();
    } else {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        // Capture only the sparse locations which adoption may change, before
        // moving the original readback into the authoritative CPU result.
        std::array<Gpu_Base_Reuse,9> retained{};
        if(job.batch.gpu_base_ticket && job.batch.gpu_base_voxels && job.batch.dispatched_vulkan &&
           job.batch.gpu_indices.size()<=retained.size() &&
           job.materials.size()==job.batch.gpu_indices.size()*Gpu_Base_Reuse::words) {
            const auto original=std::span<const uint32_t>(job.materials);
            for(size_t i=0;i<job.batch.gpu_indices.size();++i)
                retained[i]=Gpu_Base_Reuse::capture(job.batch.gpu_base_ticket,uint32_t(i),
                    original.subspan(i*Gpu_Base_Reuse::words,Gpu_Base_Reuse::words));
        }
#endif
        accepted = generator && (job.batch.gpu_base_voxels
            ? generator->adopt_gpu_base(job.batch.prepared, job.batch.gpu_indices,
                                        std::move(job.materials))
            : generator->adopt_gpu_materials(job.batch.prepared, job.batch.gpu_indices,
                                             std::move(job.materials), job.encoding));
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        const char* mode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_OVERLAY");
        if (accepted && job.batch.gpu_base_voxels && job.batch.dispatched_vulkan &&
            (!mode || std::string_view(mode)!="0") && !m_gpu_disabled.load()) {
            try {
                // At most one decorated level per admitted column, with the same credit.
                // Skip unresolved sky layers before generating placement commands.
                for (const auto& build : job.batch.builds) {
                    if (!build.chunk) continue;
                    const auto* words=generator->resolved_gpu_base(job.batch.prepared,build.prepared_index);
                    if (!words) continue;
                    std::span<const uint32_t> base(words,Gpu_Overlay_Work::block_words);
                    if (std::any_of(base.begin(),base.end(),[](uint32_t w){return uint16_t(w)==0xffffu || uint16_t(w>>16u)==0xffffu;})) continue;
                    static thread_local std::vector<uint32_t> commands;
                    Generation_Overlay overlay(build.chunk->get_chunk_x(),build.chunk->get_chunk_y(),build.chunk->get_chunk_z(),commands);
                    collect_generation_overlay(*generator,overlay);
                    auto work=std::make_unique<Gpu_Overlay_Work>();
                    if (work->prepare(build.prepared_index,base,commands)) {
                        const auto pos=std::find(job.batch.gpu_indices.begin(),job.batch.gpu_indices.end(),build.prepared_index);
                        if(pos!=job.batch.gpu_indices.end()) {
                            const size_t ordinal=size_t(pos-job.batch.gpu_indices.begin());
                            if(ordinal<retained.size())work->reuse=retained[ordinal];
                        }
                        const auto& dim=generator->get_dimension();
                        const int* heights=generator->prepared_terrain_heights(job.batch.prepared);
                        if(dim.has_sky_light && dim.ground && heights) {
                            Generation_Sky::prepare(work->sky_input,heights,build.chunk->get_chunk_y()*Config::chunk_height,
                                Config::world_min_y,Config::world_max_y,Block_Registry::get_instance().sky_transparent_table());
                            const char* seedMode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_LIGHT_SEEDS");
                            if (!seedMode || std::string_view(seedMode)!="0")
                                Generation_Sky::prepare_seeds(work->sky_input,Block_Registry::get_instance().light_emission_table(),
                                    build.chunk->get_chunk_y()*Config::chunk_height,Config::world_min_y,Config::world_max_y);
                            const char* propagationMode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_LIGHT_PROPAGATION");
                            if (Generation_Sky::has_seeds(work->sky_input.size()) &&
                                (!propagationMode || std::string_view(propagationMode)!="0")) {
                                const char* spatialMode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_LIGHT_SPATIAL");
                                work->prepare_propagation(Block_Registry::get_instance().light_emission_table(),
                                    !spatialMode || std::string_view(spatialMode)!="0");
                            }
                        }
                        job.batch.overlay=std::move(work); break;
                    }
                }
            } catch (...) { job.batch.overlay.reset(); }
        }
#endif
    }
    bool rejected = false;
    {
        std::scoped_lock lock(m_job_mutex,m_gpu_queue_mutex);
        if (job.epoch != m_gpu_validation_epoch) return;
        if (!m_stop_workers && job.batch.generation_id == m_generation_id) {
            if (!accepted) {
                if (!overlay_phase) m_gpu_disabled.store(true);
                rejected = true;
            }
            if (job.batch.overlay && !m_gpu_disabled.load()) {
                // Prefer a validated continuation while its original GPU base
                // can still be present. Never wait for it or hold the queue idle.
                if(job.batch.overlay->reuse.ticket)m_gpu_pending.emplace_front(std::move(job.batch));
                else m_gpu_pending.emplace_back(std::move(job.batch));
                return; // the original credit now covers overlay submission and verification
            }
            publish_gpu_batch_locked(std::move(job.batch));
        }
        m_gpu_inflight.fetch_sub(1);
    }
    if (rejected) LOG_WARN(overlay_phase ? "GPU worldgen: overlay parity failed, CPU replay" : "GPU worldgen: material parity check failed, CPU fallback");
    wake_workers();
}

void Chunk_Manager::clear_gpu_worldgen() {
    // Only called by the main thread with an active GL context (before world teardown).
    {
        std::scoped_lock lock(m_job_mutex, m_gpu_queue_mutex);
        ++m_gpu_validation_epoch;
        m_gpu_validation_pending.clear();
        m_gpu_pending.clear();
        m_gpu_inflight.store(0);
    }
    m_gpu_active.reset();
    m_gpu_worldgen.reset();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    m_vk_worldgen.reset();
#endif
    m_gpu_slow_batches = 0;
    m_gpu_completed_batches = 0;
    m_gpu_total_ms = 0.0;
}

void Chunk_Manager::pump_gpu_worldgen() {
    if (!m_world_generator) return;
    if (m_gpu_active) {
        std::vector<uint32_t> materials;
        double gpu_ms = 0.0;
        bool complete=false, failed=false;
        auto encoding = Gpu_Material_Result::Encoding::Legacy32;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if (m_gpu_active->dispatched_vulkan) {
            encoding = Gpu_Material_Result::Encoding::Packed16;
            complete = m_vk_worldgen && m_vk_worldgen->poll(materials, gpu_ms);
            failed = !m_vk_worldgen || !m_vk_worldgen->enabled();
            if(complete && m_gpu_active->overlay)
                m_gpu_active->overlay_reference=m_vk_worldgen->overlay_reference();
            if(complete && !m_gpu_active->overlay && m_gpu_active->gpu_base_voxels) {
                const char* reuseMode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_BASE_REUSE");
                if(!reuseMode || std::string_view(reuseMode)!="0")
                    m_gpu_active->gpu_base_ticket=m_vk_worldgen->base_ticket();
            }
        } else
#endif
        {complete=m_gpu_worldgen && m_gpu_worldgen->poll(materials,gpu_ms);failed=!m_gpu_worldgen || !m_gpu_worldgen->enabled();}
        const bool timed_out = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - m_gpu_active->started).count() > 0.5;
        if (complete || timed_out || failed) {
            if(failed)m_gpu_disabled.store(true);
            if (timed_out && !complete) {
                LOG_WARN("GPU worldgen: stalled over 500 ms, CPU fallback");
                m_gpu_disabled.store(true);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
                if (m_gpu_active->dispatched_vulkan) {
                    if (m_vk_worldgen) m_vk_worldgen->abandon();
                } else
#endif
                if (m_gpu_worldgen) m_gpu_worldgen->abandon();
            }
            if (complete && !materials.empty() &&
                m_gpu_active->generation_id == m_generation_id) {
                if (!m_gpu_active->overlay) {
                    ++m_gpu_completed_batches;
                    m_gpu_total_ms += gpu_ms;
                    if (m_gpu_completed_batches == 1 || m_gpu_completed_batches % 32 == 0) {
                        LOG_INFO(std::string(m_gpu_active->gpu_base_voxels ? "GPU worldgen base voxels: " : "GPU worldgen materials: ") + std::to_string(m_gpu_completed_batches) +
                            " column batches, GPU avg " +
                            std::to_string(m_gpu_total_ms / static_cast<double>(m_gpu_completed_batches)) +
                            " ms per batch");
                    }
                    if (!m_gpu_force) {
                        m_gpu_slow_batches = gpu_ms > 2.5 ? m_gpu_slow_batches + 1 : 0;
                        if (m_gpu_slow_batches >= 2) {
                            LOG_WARN("GPU worldgen: batch exceeds 2.5 ms, disabling to protect FPS");
                            m_gpu_disabled.store(true);
                        }
                    }
                }
            } else if (complete && materials.empty()) {
                m_gpu_disabled.store(true);
            }
            // Transfer ownership of the readback to a CPU worker. Keep the admission
            // credit until validation publishes all build jobs or the epoch is cleared.
            const bool handed_off = complete && !materials.empty() &&
                queue_gpu_validation(std::move(*m_gpu_active), std::move(materials), encoding);
            if (!handed_off) {
                publish_gpu_batch(std::move(*m_gpu_active));
                m_gpu_inflight.fetch_sub(1);
            }
            m_gpu_active.reset();
        }
        // Do not dispatch a new compute batch during a completion/readback frame.
        return;
    }

    Gpu_Batch batch;
    {
        std::lock_guard<std::mutex> lock(m_gpu_queue_mutex);
        if (m_gpu_pending.empty()) return;
        batch = std::move(m_gpu_pending.front());
        m_gpu_pending.pop_front();
    }
    if (batch.generation_id != m_generation_id || m_gpu_disabled.load() || (m_vulkan_primary && !m_vk_worldgen_ready.load())) {
        publish_gpu_batch(std::move(batch));
        m_gpu_inflight.fetch_sub(1);
        return;
    }
    // The worker owns extraction/packing; the render thread only submits the prepared data.
    const bool valid = batch.overlay ? m_vulkan_primary : (batch.input && batch.input->vulkan == m_vulkan_primary);
    bool started = false;
    if (valid && batch.overlay) {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        started = m_vk_worldgen && m_vk_worldgen->start_overlay(*batch.overlay);
#endif
    } else if (valid) {
        const auto& input = *batch.input;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if (m_vulkan_primary && m_vk_worldgen_runtime) {
            if (!m_vk_worldgen) m_vk_worldgen = std::make_unique<OptiCraft::Vulkan::VulkanMaterialWorldgen>(*m_vk_worldgen_runtime);
            started = m_vk_worldgen->start(*m_world_generator, input.cx, input.cz,
                input.columns, input.ys, input.region);
        } else
#endif
        if (!m_vulkan_primary) {
            if (!m_gpu_worldgen) m_gpu_worldgen = std::make_unique<Gpu_Worldgen>();
            started = m_gpu_worldgen->start(*m_world_generator, input.cx, input.cz,
                input.columns, input.ys);
        }
    }
    batch.dispatched_vulkan = valid && (bool(batch.overlay) || batch.input->vulkan);
    batch.input.reset(); // start() synchronously copies input into its own buffers
    if (!started) {
        if (valid && !batch.overlay) {
            LOG_WARN("GPU worldgen: unavailable, returning column to CPU workers");
            m_gpu_disabled.store(true);
        }
        publish_gpu_batch(std::move(batch));
        m_gpu_inflight.fetch_sub(1);
        return;
    }
    batch.started = std::chrono::steady_clock::now();
    m_gpu_active.emplace(std::move(batch));
}

void Chunk_Manager::disk_reader_loop() {
    // Пачка за раз: все чанки одного региона читаются за один проход, в порядке расположения на диске.
    constexpr size_t kReadBatch = 64;
    while (true) {
        std::vector<Chunk_Job> batch;
        const World_Generator* generator = nullptr;
        const Texture_Atlas* atlas = nullptr;
        World_File world_file;
        std::string folder;
        uint64_t generation = 0;
        {
            std::unique_lock<std::mutex> lock(m_job_mutex);
            m_job_available.wait(lock, [this] { return m_stop_workers || !m_pending_disk_reads.empty(); });
            if (m_stop_workers) return;
            while (!m_pending_disk_reads.empty() && batch.size() < kReadBatch) {
                batch.push_back(m_pending_disk_reads.front());
                m_pending_disk_reads.pop_front();
            }
            // Снимок мира берём под тем же мьютексом, что и задачу (см. worker_loop).
            generator = m_world_generator;
            atlas = m_texture_atlas;
            world_file = m_world_file;
            folder = m_generation_folder;
            generation = m_generation_id;
        }

        const auto region = Region_File::get(world_file.get_region_path(folder));
        std::vector<Region_File::Key> keys;
        std::vector<size_t> owners;   // индекс задачи в batch для каждого ключа
        for (size_t i = 0; i < batch.size(); ++i) {
            if (batch[i].generation_id != generation || !region || !generator) continue;
            keys.push_back({batch[i].position.x, batch[i].position.y, batch[i].position.z});
            owners.push_back(i);
        }

        std::vector<uint32_t> stages;
        if (!keys.empty()) m_chunk_io->read_batch(region, keys, stages);

        // Задачи, которые не удалось прочитать или построить, уходят генератору; устаревшие — отбрасываются.
        std::vector<bool> handled(batch.size(), false);
        for (size_t k = 0; k < keys.size(); ++k) {
            const Chunk_Job& job = batch[owners[k]];
            handled[owners[k]] = true;
            if (stages[k] == Chunk_IO::kNone) {
                requeue_generation(job);
                continue;
            }

            Chunk_Ptr chunk(m_chunk_pool->acquire(job.position.x, job.position.y, job.position.z, *generator),
                            Chunk_Slot_Release{m_chunk_pool.get()});
            if (!chunk) {
                m_chunk_io->release_stage(stages[k]);
                requeue_generation(job);
                continue;
            }
            chunk->get_blocks_mutable() = m_chunk_io->stage(stages[k]);
            m_chunk_io->release_stage(stages[k]);
            chunk->recalculate_metadata();
            chunk->clear_modified();
            chunk->set_texture_atlas(atlas);
            init_chunk_sky_light(*chunk, *generator, false);

            m_completed_jobs.push({job.position, job.generation_id, std::move(chunk)});
        }
        // Задачи без ключа (старый мир или нет региона): пусть решает генератор, он же проверит легаси-файлы.
        for (size_t i = 0; i < batch.size(); ++i) {
            if (!handled[i] && batch[i].generation_id == generation) requeue_generation(batch[i]);
        }
    }
}

void Chunk_Manager::worker_loop(bool dedicated_gl_input) {
    while (true) {
        Generation_Job generation_item;
        Chunk_Column_Job column_job;
        Chunk_Build_Job build_job;
        Region_Prep_Job region_prep_job;
        std::optional<Gpu_Validation_Job> gpu_validation;
        Mesh_Job mesh_job;
        bool has_generation_job = false;
        bool has_build_job = false;
        bool has_region_prep_job = false;
        bool has_mesh_job = false;
        const World_Generator* generator = nullptr;
        World_File world_file;
        std::string generation_folder;
        bool mesh_dedicated=false;
        {
            std::unique_lock<std::mutex> lock(m_job_mutex);
            m_sleepers.fetch_add(1);
            m_job_available.wait(lock, [this, dedicated_gl_input] {
                if (m_stop_workers) return true;
                if (dedicated_gl_input && !m_vulkan_primary_worker.load(std::memory_order_relaxed)) return m_pending_mesh_count.load() > 0;
                if (!m_gpu_validation_pending.empty()) return true;
                if (!m_pending_region_prep_jobs.empty()) return true;
                if (m_pending_mesh_count.load() > 0) return true;
                return m_pending_job_count.load() > 0;
            });
            m_sleepers.fetch_sub(1);
            if (m_stop_workers) return;
            mesh_dedicated=dedicated_gl_input && !m_vulkan_primary_worker.load(std::memory_order_relaxed);
            if (!mesh_dedicated && !m_gpu_validation_pending.empty()) {
                gpu_validation.emplace(std::move(m_gpu_validation_pending.front()));
                m_gpu_validation_pending.pop_front();
                generator = m_world_generator;
            } else if (!mesh_dedicated && !m_pending_region_prep_jobs.empty()) {
                region_prep_job = m_pending_region_prep_jobs.front();
                m_pending_region_prep_jobs.pop_front();
                has_region_prep_job = true;
            }
        }

        if (gpu_validation) {
            validate_gpu_batch(std::move(*gpu_validation), generator);
            continue;
        }

        // Cold-region preparation is popped first (above) so it cannot be starved by meshes.
        // Otherwise meshes retain priority over ordinary column/build tasks.
        if (!has_region_prep_job && m_pending_mesh_count.load() > 0) {
            std::unique_ptr<Mesh_Job> pending;
            if (m_pending_mesh_jobs.try_pop(pending)) {
                mesh_job = std::move(*pending);
                m_pending_mesh_count.fetch_sub(1);
                has_mesh_job = true;
            }
        }

        if (!has_region_prep_job && !has_mesh_job) {
            if (mesh_dedicated || !m_pending_jobs.try_pop(generation_item)) continue;
            m_pending_job_count.fetch_sub(1);
            if (auto* column = std::get_if<Chunk_Column_Job>(&generation_item)) {
                column_job = std::move(*column);
            } else if (auto* build = std::get_if<Chunk_Build_Job>(&generation_item)) {
                build_job = std::move(*build);
                has_build_job = true;
            }
        }

        // Take a consistent world snapshot before touching a chunk or writing a save record.
        {
            std::lock_guard<std::mutex> lock(m_job_mutex);
            if (!has_mesh_job) {
                const uint64_t task_generation = has_build_job
                    ? build_job.job.generation_id
                    : (has_region_prep_job ? region_prep_job.generation_id : column_job.generation_id);
                has_generation_job = task_generation == m_generation_id;
            }
            generator = m_world_generator;
            world_file = m_world_file;
            generation_folder = m_generation_folder;
        }

        if (has_generation_job && has_region_prep_job) {
            if (!generator) continue;
            bool prep_failed = false;
            try {
                generator->prewarm_generation_region_parts_for_chunk(
                    region_prep_job.chunk_x, region_prep_job.chunk_z, region_prep_job.parts_mask);
            } catch (const std::exception& e) {
                prep_failed = true;
                LOG_WARN(std::string("Regional generation prewarm failed: ") + e.what());
            } catch (...) {
                prep_failed = true;
                LOG_WARN("Regional generation prewarm failed with an unknown exception");
            }
            const uint8_t missing_parts = prep_failed ? 0 :
                generator->generation_region_missing_parts_for_chunk(
                    region_prep_job.chunk_x, region_prep_job.chunk_z);
            const bool region_ready = missing_parts == 0;

            {
                std::lock_guard<std::mutex> lock(m_job_mutex);
                const auto active = m_regions_preparing.find(region_prep_job.region_key);
                if (!m_stop_workers && region_prep_job.generation_id == m_generation_id &&
                    active != m_regions_preparing.end() &&
                    active->second == region_prep_job.generation_id) {
                    auto queued = m_region_prep_queued_mask.find(region_prep_job.region_key);
                    if (queued != m_region_prep_queued_mask.end())
                        queued->second = static_cast<uint8_t>(queued->second & ~region_prep_job.parts_mask);

                    if (region_ready) {
                        const auto waiting = m_region_waiting_columns.find(region_prep_job.region_key);
                        if (waiting != m_region_waiting_columns.end()) {
                            for (Chunk_Column_Job& ready_column : waiting->second) {
                                if (ready_column.generation_id != m_generation_id || ready_column.chunks.empty())
                                    continue;
                                if (prep_failed) {
                                    // A failed regional build must not create an infinite retry loop.
                                    for (const Chunk_Job& job : ready_column.chunks)
                                        m_completed_jobs.push({job.position, job.generation_id, nullptr});
                                    continue;
                                }
                                const int priority = ready_column.priority == std::numeric_limits<int>::max()
                                    ? 0 : ready_column.priority;
                                m_pending_jobs.push(Generation_Job{std::move(ready_column)}, priority);
                                m_pending_job_count.fetch_add(1);
                            }
                            m_region_waiting_columns.erase(waiting);
                        }
                        m_regions_preparing.erase(active);
                        m_region_prep_queued_mask.erase(region_prep_job.region_key);
                    } else {
                        const auto waiting = m_region_waiting_columns.find(region_prep_job.region_key);
                        const int retry_priority = waiting != m_region_waiting_columns.end() &&
                            !waiting->second.empty() ? waiting->second.front().priority : region_prep_job.priority;
                        schedule_region_preparation_locked(region_prep_job.chunk_x,
                            region_prep_job.chunk_z, region_prep_job.generation_id,
                            retry_priority, region_prep_job.region_key, missing_parts);
                    }
                }
            }
            wake_workers();
            continue;
        }

        // Cache eviction or a concurrent cache reset can occur between scheduling and execution.
        // Never let an ordinary chunk worker pay a cold regional build: route the whole column
        // back through the prewarm queue instead of blocking six generation workers on one future.
        if (has_generation_job && !has_build_job && !has_region_prep_job && generator &&
            !generator->generation_region_ready_for_chunk(column_job.chunk_x, column_job.chunk_z)) {
            enqueue_generation_column(std::move(column_job));
            continue;
        }

        if (has_generation_job) {
            OC_ZONE("ChunkWorker::generate chunk");
            if (!generator) continue;
            const auto save_and_publish = [&](const Chunk_Job& job, Chunk_Ptr chunk,
                                              const std::shared_ptr<Region_File>& region) {
                if (!chunk) {
                    m_completed_jobs.push({job.position, job.generation_id, nullptr});
                    return;
                }
                const Region_File::Key key{job.position.x, job.position.y, job.position.z};
                if (!region || !m_chunk_io->enqueue_write(region, key, chunk->get_blocks())) {
                    if (!world_file.save_chunk(job.position.x, job.position.y, job.position.z,
                                               generation_folder, chunk->get_blocks())) {
                        LOG_WARN("Cannot save generated chunk " +
                            std::to_string(job.position.x) + " " +
                            std::to_string(job.position.y) + " " +
                            std::to_string(job.position.z));
                    }
                }
                m_completed_jobs.push({job.position, job.generation_id, std::move(chunk)});
            };

            if (has_build_job) {
                if (!build_job.chunk || !build_job.prepared) continue;
                if (!build_job.overlay_result.empty()) {
                    build_job.chunk->adopt_generation_overlay(build_job.overlay_result,build_job.overlay_edits);
                    build_job.chunk->set_overlay_reference(std::move(build_job.overlay_reference));
                } else {
                    generator->generate_prepared_chunk(build_job.prepared, build_job.prepared_index,
                        *build_job.chunk);
                    build_job.chunk->finish_generation(false, true);
                }
                const std::span<const uint32_t> lightPayload(build_job.overlay_sky);
                const auto cutoffs=lightPayload.first(std::min(lightPayload.size(),Generation_Sky::columns));
                init_chunk_sky_light(*build_job.chunk, *generator, false,
                    generator->prepared_terrain_heights(build_job.prepared),cutoffs);
                constexpr size_t seedEnd=Generation_Sky::columns+Generation_Sky::seed_words;
                if ((lightPayload.size()==seedEnd || lightPayload.size()==seedEnd+Generation_Sky::seed_words) &&
                    build_job.overlay_result.size()>=Gpu_Overlay_Work::block_words) {
                    const auto seeds=lightPayload.subspan(Generation_Sky::columns,Generation_Sky::seed_words);
                    const auto blocks=std::span<const uint32_t>(build_job.overlay_result).first(Gpu_Overlay_Work::block_words);
                    if (!build_job.chunk->adopt_initial_light_seeds(seeds,blocks,
                        Block_Registry::get_instance().light_emission_table()))
                        LOG_WARN("GPU worldgen: packed light seed parity failed, CPU fallback");
                    else if(lightPayload.size()>seedEnd && !build_job.chunk->adopt_local_block_light(
                        seeds,lightPayload.subspan(seedEnd),blocks,Block_Registry::get_instance().sky_transparent_table()))
                        LOG_WARN("GPU worldgen: local light parity failed, CPU propagation");
                }
                const auto region = Region_File::get(
                    world_file.get_region_path(generation_folder));
                save_and_publish(build_job.job, std::move(build_job.chunk), region);
            } else {
                if (column_job.chunks.empty()) continue;
                struct Fresh_Chunk {
                    Chunk_Job job;
                    Chunk_Ptr chunk;
                };
                std::vector<Fresh_Chunk> fresh;
                fresh.reserve(column_job.chunks.size());
                const auto region = Region_File::get(
                    world_file.get_region_path(generation_folder));

                // Disk data wins over procedural generation. Definitively empty chunks are
                // completed immediately; all remaining Y levels share one immutable context.
                // Compute the conservative terrain ceiling at most once per X/Z stack instead
                // of resampling five expensive climate columns for every high-altitude chunk.
                std::optional<int> column_air_ceiling;
                for (const Chunk_Job& job : column_job.chunks) {
                    if (job.generation_id != column_job.generation_id) continue;
                    Chunk_Ptr chunk(m_chunk_pool->acquire(job.position.x, job.position.y,
                                                           job.position.z, *generator),
                                    Chunk_Slot_Release{m_chunk_pool.get()});
                    if (!chunk) {
                        m_completed_jobs.push({job.position, job.generation_id, nullptr});
                        continue;
                    }
                    chunk->set_texture_atlas(m_texture_atlas);
                    if (world_file.load_chunk(job.position.x, job.position.y, job.position.z,
                                              generation_folder, chunk->get_blocks_mutable())) {
                        chunk->recalculate_metadata();
                        chunk->clear_modified();
                        init_chunk_sky_light(*chunk, *generator, false);
                        m_completed_jobs.push({job.position, job.generation_id, std::move(chunk)});
                        continue;
                    }

                    const int base_y = job.position.y * Config::chunk_height;
                    if (!column_air_ceiling &&
                        base_y > World_Generator::sea_level() &&
                        base_y + Config::chunk_height - 1 < 200) {
                        column_air_ceiling = generator->conservative_column_air_ceiling(
                            column_job.chunk_x, column_job.chunk_z);
                    }
                    if (generator->chunk_is_definitely_air(job.position.x, job.position.y,
                                                            job.position.z, column_air_ceiling)) {
                        chunk->get_blocks_mutable().fill(Block_Types::Air);
                        chunk->finish_generation(true);
                        init_chunk_sky_light(*chunk, *generator, true);
                        save_and_publish(job, std::move(chunk), region);
                    } else {
                        fresh.push_back({job, std::move(chunk)});
                    }
                }

                if (!fresh.empty()) {
                    std::vector<int> chunk_ys;
                    chunk_ys.reserve(fresh.size());
                    for (const Fresh_Chunk& item : fresh) chunk_ys.push_back(item.job.position.y);
                    auto prepared = generator->prepare_chunk_column(
                        column_job.chunk_x, column_job.chunk_z, chunk_ys);

                    // A prepared column may be sent to an optional GPU stage for materials or base voxels.
                    // The identical CPU build remains the
                    // single point of finalization, lighting and save publication.
                    Gpu_Batch gpu_batch;
                    gpu_batch.generation_id = column_job.generation_id;
                    gpu_batch.prepared = prepared;
                    gpu_batch.builds.reserve(fresh.size());
                    for (size_t i = 0; i < fresh.size(); ++i) {
                        Chunk_Build_Job build;
                        build.job = fresh[i].job;
                        build.chunk = std::move(fresh[i].chunk);
                        build.prepared = prepared;
                        build.prepared_index = i;
                        gpu_batch.builds.emplace_back(std::move(build));
                    }
                    // try_submit only moves from gpu_batch if accepted.
                    if (!try_submit_gpu_column(std::move(gpu_batch), *generator)) {
                        for (Chunk_Build_Job& build : gpu_batch.builds) {
                            const int priority = build.job.priority;
                            m_pending_jobs.push(Generation_Job{std::move(build)}, priority);
                            m_pending_job_count.fetch_add(1);
                        }
                        wake_workers();
                    }
                }
            }
        } else if (has_mesh_job) {
            OC_ZONE("ChunkWorker::build mesh");
            if (!m_texture_atlas) {
                continue;
            }

            // The initial mesh must reflect *resident* neighbours, not a procedural prediction.
            // A missing chunk may later load as air, saved player edits, or a decorated structure.
            // Guessing with World_Generator::get_block() could hide real border faces indefinitely,
            // especially when the arriving neighbour was entirely air. The arrival path below
            // invalidates affected resident borders, so exposed temporary faces are corrected.
            // Diagonals are read from the snapshot ring; absent ring cells are air as well.
            const Mesh_Job& snapshot = mesh_job;
            Chunk_Neighbor_Lookup lookup = [&snapshot](int wx, int wy, int wz) -> Block_Types {
                const int local_x = wx - snapshot.position.x * Config::chunk_size;
                const int local_y = wy - snapshot.position.y * Config::chunk_height;
                const int local_z = wz - snapshot.position.z * Config::chunk_size;

                int neighbor_index = -1;
                if (local_x < 0) neighbor_index = 0;
                else if (local_x >= Config::chunk_size) neighbor_index = 1;
                else if (local_y < 0) neighbor_index = 2;
                else if (local_y >= Config::chunk_height) neighbor_index = 3;
                else if (local_z < 0) neighbor_index = 4;
                else if (local_z >= Config::chunk_size) neighbor_index = 5;

                // For edges/corners, a face snapshot is NOT a valid substitute for a diagonal
                // chunk: otherwise wrapping the second coordinate samples unrelated blocks.
                // Missing diagonal snapshots are treated as air until their chunks arrive.
                const int out_axes = int(local_x < 0 || local_x >= Config::chunk_size) +
                                     int(local_y < 0 || local_y >= Config::chunk_height) +
                                     int(local_z < 0 || local_z >= Config::chunk_size);
                if (out_axes >= 2) {
                    const int ring = chunk_ring_index(local_x, local_y, local_z);
                    if (ring >= 0 && snapshot.ring_valid[ring]) {
                        return static_cast<Block_Types>(snapshot.ring_blocks[ring]);
                    }
                } else if (neighbor_index >= 0 && snapshot.neighbor_blocks[neighbor_index]) {
                    const int nlx = ((local_x % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const int nly = ((local_y % Config::chunk_height) + Config::chunk_height) % Config::chunk_height;
                    const int nlz = ((local_z % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const auto& face = *snapshot.neighbor_blocks[neighbor_index];
                    // -X/+X faces are indexed by (z,y), -Y/+Y by (x,z), -Z/+Z by (x,y).
                    if (neighbor_index == 0 || neighbor_index == 1) return face.get(nlz, nly);
                    if (neighbor_index == 2 || neighbor_index == 3) return face.get(nlx, nlz);
                    return face.get(nlx, nly);
                }

                // Область захвата: за её горизонтальными границами мира «нет» — воздух, а не
                // продолжение рельефа от генератора (иначе у края кадра не будет боковых граней).
                if (snapshot.clip.active) {
                    const int ncx = floor_div_chunk(wx, Config::chunk_size);
                    const int ncz = floor_div_chunk(wz, Config::chunk_size);
                    if (ncx < snapshot.clip.min_cx || ncx > snapshot.clip.max_cx ||
                        ncz < snapshot.clip.min_cz || ncz > snapshot.clip.max_cz) {
                        return Block_Types::Air;
                    }
                }

                // No loaded neighbour: show the exposed face now. A newly resident neighbour
                // will dirty this mesh if the common border contains any real geometry.
                return Block_Types::Air;
            };

            // Тот же принцип поиска соседа, но для света — фолбэк 0 (не World_Generator,
            // у света нет "процедурного" источника за пределами загруженного мира).
            Chunk_Light_Lookup light_lookup = [&snapshot](int wx, int wy, int wz) -> uint8_t {
                const int local_x = wx - snapshot.position.x * Config::chunk_size;
                const int local_y = wy - snapshot.position.y * Config::chunk_height;
                const int local_z = wz - snapshot.position.z * Config::chunk_size;

                int neighbor_index = -1;
                if (local_x < 0) neighbor_index = 0;
                else if (local_x >= Config::chunk_size) neighbor_index = 1;
                else if (local_y < 0) neighbor_index = 2;
                else if (local_y >= Config::chunk_height) neighbor_index = 3;
                else if (local_z < 0) neighbor_index = 4;
                else if (local_z >= Config::chunk_size) neighbor_index = 5;

                if (neighbor_index >= 0 && snapshot.neighbor_light[neighbor_index]) {
                    const int nlx = ((local_x % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const int nly = ((local_y % Config::chunk_height) + Config::chunk_height) % Config::chunk_height;
                    const int nlz = ((local_z % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const auto& face = *snapshot.neighbor_light[neighbor_index];
                    if (neighbor_index == 0 || neighbor_index == 1) return face.get(nlz, nly);
                    if (neighbor_index == 2 || neighbor_index == 3) return face.get(nlx, nlz);
                    return face.get(nlx, nly);
                }

                // За границей области захвата — открытое небо (небесный свет 15 в старшем
                // ниббле), чтобы боковые грани среза не были чёрными.
                if (snapshot.clip.active) {
                    const int ncx = floor_div_chunk(wx, Config::chunk_size);
                    const int ncz = floor_div_chunk(wz, Config::chunk_size);
                    if (ncx < snapshot.clip.min_cx || ncx > snapshot.clip.max_cx ||
                        ncz < snapshot.clip.min_cz || ncz > snapshot.clip.max_cz) {
                        return 0xF0;
                    }
                }

                // Над верхней границей загруженного столба небо открыто (та же логика, что у
                // прямого света в recompute_sky_lighting): иначе грани у края окна темнеют.
                if (neighbor_index == 3) return 0xF0;

                return 0;
            };

            // Neighbour fluid metadata is sourced from the same resident snapshots.
            // No neighbour means air, so metadata defaults to zero.
            Chunk_Meta_Lookup meta_lookup = [&snapshot](int wx, int wy, int wz) -> uint8_t {
                const int local_x = wx - snapshot.position.x * Config::chunk_size;
                const int local_y = wy - snapshot.position.y * Config::chunk_height;
                const int local_z = wz - snapshot.position.z * Config::chunk_size;

                int neighbor_index = -1;
                if (local_x < 0) neighbor_index = 0;
                else if (local_x >= Config::chunk_size) neighbor_index = 1;
                else if (local_y < 0) neighbor_index = 2;
                else if (local_y >= Config::chunk_height) neighbor_index = 3;
                else if (local_z < 0) neighbor_index = 4;
                else if (local_z >= Config::chunk_size) neighbor_index = 5;

                if (neighbor_index >= 0 && snapshot.neighbor_blocks[neighbor_index]) {
                    const int nlx = ((local_x % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const int nly = ((local_y % Config::chunk_height) + Config::chunk_height) % Config::chunk_height;
                    const int nlz = ((local_z % Config::chunk_size) + Config::chunk_size) % Config::chunk_size;
                    const auto& face = *snapshot.neighbor_blocks[neighbor_index];
                    if (neighbor_index == 0 || neighbor_index == 1) return face.get_meta(nlz, nly);
                    if (neighbor_index == 2 || neighbor_index == 3) return face.get_meta(nlx, nlz);
                    return face.get_meta(nlx, nly);
                }
                return 0;
            };

            // Всё тяжёлое (грани, AO, свет, высоты воды) считает видеокарта; воркер лишь готовит
            // связность секций и упаковывает блоки, метаданные и свет в палитровые каналы.
            Chunk_Meshes meshes = prepare_chunk_gpu_input(mesh_job.own_blocks, mesh_job.own_light,
                                                       mesh_job.neighbor_blocks, mesh_job.neighbor_light,
                                                       mesh_job.position.x, mesh_job.position.y, mesh_job.position.z,
                                                       lookup, light_lookup, meta_lookup, mesh_job.clip.active,
                                                       mesh_job.lod_stride);
            meshes.geometry_version = mesh_job.geometry_version;
            meshes.light_only = mesh_job.light_only;
            meshes.section_update_mask = mesh_job.light_only ? 0u : mesh_job.section_update_mask;

            Mesh_Result done{mesh_job.position, mesh_job.generation_id, std::move(meshes),
                             mesh_job.priority, mesh_job.dirty_epoch, mesh_job.instance_id,
                             mesh_job.seq, mesh_job.urgent};
            if (mesh_job.urgent) {
                done.meshes.urgent_update = true;
                m_completed_urgent_mesh_jobs.push(std::move(done));
            }
            else m_completed_mesh_jobs.push(std::make_unique<Mesh_Result>(std::move(done)),
                                            mesh_job.priority);
        }
    }
}

bool Chunk_Manager::is_chunk_loaded(int cx, int cy, int cz) const {
    return m_chunks.contains(cx, cy, cz);
}

bool Chunk_Manager::save_chunk_to_disk(const Chunk& chunk) const {
    // Единственный критерий сохранения блока/метаданных — флаг modified. Его выставляют
    // Chunk::set_block / Chunk::set_meta, вызываемые через set_block_world и пакетный путь.
    // Нетронутый чанк детерминированно восстанавливается генератором по сиду,
    // поэтому записывать его незачем. Раньше выгрузка сохраняла подряд все
    // чанки, и обычная ходьба по миру превращалась в поток записей на диск.
    if (!chunk.is_modified()) return true;

    // Главный поток не ждёт диск: блоки копируются в буфер, а пачку пишет писатель Chunk_IO.
    const Region_File::Key key{chunk.get_chunk_x(), chunk.get_chunk_y(), chunk.get_chunk_z()};
    const auto region = Region_File::get(m_world_file.get_region_path(m_generation_folder));
    if (region && m_chunk_io->enqueue_write(region, key, chunk.get_blocks())) return true;

    // Буферов нет: дожидаемся очереди, чтобы более старая запись не перезаписала эту,
    // после чего сохраняем текущий снимок напрямую. Ошибка возвращается вызывающему коду.
    m_chunk_io->drain();
    const bool saved = m_world_file.save_chunk(chunk.get_chunk_x(), chunk.get_chunk_y(), chunk.get_chunk_z(),
                                               m_generation_folder, chunk.get_blocks());
    if (!saved) {
        LOG_ERROR("Chunk_Manager: синхронное сохранение чанка завершилось ошибкой " +
                  std::to_string(chunk.get_chunk_x()) + " " +
                  std::to_string(chunk.get_chunk_y()) + " " +
                  std::to_string(chunk.get_chunk_z()));
    }
    return saved;
}

void Chunk_Manager::unload_chunk(int cx, int cy, int cz) {
    if (Chunk* existing = m_chunks.find(cx, cy, cz)) {
        if (!save_chunk_to_disk(*existing)) {
            LOG_ERROR("Chunk_Manager::unload_chunk: не удалось сохранить выгружаемый чанк " +
                      std::to_string(cx) + " " + std::to_string(cy) + " " + std::to_string(cz));
        }
        m_unloaded_since_last_query.push_back({cx, cy, cz});
        set_hopper_chunk_active(cx, cy, cz, false);
        m_chunks.erase(cx, cy, cz);
        m_light_sources.erase({cx, cy, cz});   // при следующей загрузке чанка источники найдутся заново
        bool column_still_loaded = false;
        for (int stack_y = Config::world_min_chunk_y; stack_y <= Config::world_max_chunk_y; ++stack_y) {
            if (get_chunk(cx, stack_y, cz)) { column_still_loaded = true; break; }
        }
        if (!column_still_loaded) {
            const uint64_t column_key = (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) |
                                        static_cast<uint32_t>(cz);
            m_sunlight_heightmap.erase(column_key);
        } else {
            // Выгрузка верхнего/островного чанка тоже меняет высоту затенения оставшихся
            // слоёв колонки. Сохраняем прошлую heightmap как базу до следующего пересчёта.
            queue_sunlight_rebuild(cx, cz);
        }
        ++m_chunk_set_epoch;
    }
    m_requested_chunks.erase(cx, cy, cz);
    // Результат задачи, снятой для этого объекта, collect_finished_mesh_jobs отбросит по instance_id.
    // Чистка здесь нужна для состояния позиции: иначе, если на ней скоро появится новый чанк,
    // enqueue_mesh_rebuild решит, что для него уже что-то летит, и молча пропустит постановку задачи.
    m_pending_mesh_rebuilds.erase(cx, cy, cz);
    m_mesh_rebuild_requeue.erase(cx, cy, cz);
}

void Chunk_Manager::enqueue_chunk_load(int cx, int cy, int cz) {
    if (is_chunk_loaded(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
        cpu_generation_excluded({cx,cy,cz})) return;
    if (!m_world_generator) {
        LOG_ERROR("Chunk_Manager::enqueue_chunk_load: World_Generator is not set");
        return;
    }
    const int priority = chunk_job_priority(cx, cy, cz);
    const Chunk_Job chunk{{cx, cy, cz}, m_generation_id, priority};
    enqueue_chunk_column_load(cx, cz, std::vector<Chunk_Job>{chunk});
}

void Chunk_Manager::enqueue_chunk_column_load(int cx, int cz, const std::vector<Chunk_Job>& requested) {
    if (!m_world_generator || requested.empty()) return;

    Chunk_Column_Job generation_column;
    generation_column.chunk_x = cx;
    generation_column.chunk_z = cz;
    generation_column.generation_id = m_generation_id;
    generation_column.priority = std::numeric_limits<int>::max();
    generation_column.chunks.reserve(requested.size());
    std::vector<Chunk_Job> disk_jobs;
    disk_jobs.reserve(requested.size());

    const auto region = Region_File::get(m_world_file.get_region_path(m_generation_folder));
    for (const Chunk_Job& input : requested) {
        const int cy = input.position.y;
        if (input.position.x != cx || input.position.z != cz ||
            is_chunk_loaded(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
            cpu_generation_excluded({cx,cy,cz}))
            continue;

        m_requested_chunks.insert(cx, cy, cz);
        const Chunk_Job job{{cx, cy, cz}, m_generation_id,
                            input.priority >= 0 ? input.priority : chunk_job_priority(cx, cy, cz)};
        const Region_File::Key key{cx, cy, cz};
        const bool on_disk = region && m_chunk_io->has_saved(region, key);
        if (on_disk) {
            disk_jobs.push_back(job);
        } else {
            generation_column.priority = std::min(generation_column.priority, job.priority);
            generation_column.chunks.push_back(job);
        }
    }

    if (!disk_jobs.empty()) {
        {
            std::lock_guard<std::mutex> lock(m_job_mutex);
            for (const Chunk_Job& job : disk_jobs) m_pending_disk_reads.push_back(job);
        }
        m_job_available.notify_all();

        // Even disk-loaded chunks can ask World_Generator for procedural neighbour samples
        // while their mesh is built. Start warming this region before those mesh jobs need it.
        if (generation_column.chunks.empty()) {
            const uint8_t missing_parts = m_world_generator->generation_region_missing_parts_for_chunk(cx, cz);
            if (missing_parts != 0) {
                const int64_t key = generation_region_key_for_chunk(cx, cz);
                bool wake = false;
                {
                    std::lock_guard<std::mutex> lock(m_job_mutex);
                    if (!m_stop_workers && generation_column.generation_id == m_generation_id) {
                        schedule_region_preparation_locked(cx, cz, generation_column.generation_id,
                            chunk_job_priority(cx, m_player_chunk_y, cz), key, missing_parts);
                        wake = true;
                    }
                }
                if (wake) wake_workers();
            }
        }
    }

    if (!generation_column.chunks.empty()) {
        if (generation_column.priority == std::numeric_limits<int>::max())
            generation_column.priority = 0;
        enqueue_generation_column(std::move(generation_column));
    }
}

int Chunk_Manager::chunk_job_priority(int cx, int cy, int cz) const {
    const float dx = static_cast<float>(cx - m_player_chunk.x);
    const float dz = static_cast<float>(cz - m_player_chunk.y);
    const float dy = static_cast<float>(cy - m_player_chunk_y);
    const float dist2 = dx * dx + dz * dz + dy * dy * 4.0f;

    // Смещение к направлению движения: чем быстрее летит игрок (особенно по вертикали),
    // тем сильнее чанки впереди обгоняют чанки сзади. Вектор скорости переводится в
    // "шкалу чанков" (вертикаль весит ×2, как и в расстоянии выше, чтобы направления совпадали).
    const float speed = glm::length(m_player_velocity);
    float factor = 1.0f;
    if (speed > 0.5f && dist2 > 0.0f) {
        const float strength = std::clamp(speed / kSpeedFullBias, 0.0f, 1.0f) * 0.75f;
        const glm::vec3 dir = m_player_velocity / speed;
        const glm::vec3 off = glm::vec3(dx, dy * 2.0f, dz);
        const float cos_angle = glm::dot(off / glm::length(off), dir);
        factor = cos_angle > 0.0f ? 1.0f - strength * cos_angle          // впереди: ближе по приоритету
                                  : 1.0f + strength * 0.5f * -cos_angle; // сзади: дальше по приоритету
    }
    return static_cast<int>(dist2 * factor * 16.0f);
}

size_t Chunk_Manager::max_inflight_chunks() const {
    const unsigned int hw = std::max(1u, std::thread::hardware_concurrency());
    const size_t base = hw <= 4 ? 24u : (hw <= 8 ? 48u : 96u);
    // A small look-ahead bonus helps fast flight, but unlike the old +1 per block/s
    // rule it cannot flood a modest CPU with hundreds of speculative chunk jobs.
    const size_t speed_bonus = static_cast<size_t>(std::clamp(
        glm::length(m_player_velocity) / 25.0f, 0.0f, 16.0f));
    return base + speed_bonus;
}

bool Chunk_Manager::update_vertical_window() {
    OC_ZONE("ChunkMgr::update_vertical_window");
    // Keep every column of the X/Z square at the configured Y range even during
    // fast vertical flight. Shrinking it when flying removed existing terrain
    // and invalidated GPU residency while the player was looking at mountains.
    const bool changed = m_vertical_half != m_vertical_normal;
    m_vertical_half = m_vertical_normal;
    return changed;
}

void Chunk_Manager::set_vertical_radius(int half) {
    const int clamped = std::clamp(half, Config::vertical_render_min, Config::vertical_render_max);
    if (clamped == m_vertical_normal) return;
    cancel_all_gpu_promotions();
    m_vertical_normal = clamped;
    m_vertical_half = clamped;
    // Как и при смене горизонтальной дальности: заставляем update_player_position пересчитать
    // загрузку и выгрузку под новое окно по высоте.
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
}

uint8_t Chunk_Manager::view_ring_of(const glm::ivec3& position) const {
    const int ring = std::max({std::abs(position.x - m_player_chunk.x),
                               std::abs(position.z - m_player_chunk.y),
                               std::abs(position.y - m_player_chunk_y)});
    return static_cast<uint8_t>(std::min(ring, 255));
}

int Chunk_Manager::desired_lod_stride(int cx, int cy, int cz, int current_stride) const {
    if (m_player_chunk.x == std::numeric_limits<int>::min() ||
        m_player_chunk.y == std::numeric_limits<int>::min() ||
        m_player_chunk_y == std::numeric_limits<int>::min()) return 1;

    // Select a coarse mesh by Chebyshev ring, matching the chunk streaming priority.
    // The 1/2/4 levels are rebuilt asynchronously; the current GPU mesh remains visible
    // until its replacement has been generated and uploaded.
    const int dx = std::abs(cx - m_player_chunk.x);
    const int dz = std::abs(cz - m_player_chunk.y);
    const int dy = std::abs(cy - m_player_chunk_y);
    const int ring = std::max({dx, dz, dy});

    const int radius = std::max(1, std::max(m_load_radius, m_vertical_half));
    const int near_limit = std::max(3, (radius * 35 + 99) / 100);
    const int mid_limit = std::max(near_limit + 2, (radius * 70 + 99) / 100);

    // One-ring hysteresis prevents LOD oscillation at a boundary when the player
    // walks back and forth along a chunk edge.
    if (current_stride <= 1) {
        if (ring <= near_limit + 1) return 1;
        return ring <= mid_limit + 1 ? 2 : 4;
    }
    if (current_stride <= 2) {
        if (ring < near_limit - 1) return 1;
        if (ring <= mid_limit + 1) return 2;
        return 4;
    }
    if (ring > mid_limit - 1) return 4;
    return ring < near_limit - 1 ? 1 : 2;
}

void Chunk_Manager::refresh_view_rings() {
    OC_ZONE("ChunkMgr::refresh_view_rings");
    ++m_view_generation;
    std::vector<glm::ivec3> entered_near;   // чанки, которые только что вошли в кольца 0–1 без меша
    m_chunks.for_each([&](const glm::ivec3& key, Chunk_Ptr& chunk) {
        const uint8_t before = chunk->get_view_ring();
        const uint8_t ring = view_ring_of(key);
        chunk->set_view_ring(ring, m_view_generation);
        if (ring <= 1 && before > 1 && chunk->get_mesh_version() == 0) {
            entered_near.push_back(key);
        }
    });
    // Ближние чанки без меша не ждут очереди: постановка с приоритетом кольца уходит первой.
    for (const glm::ivec3& key : entered_near) {
        enqueue_mesh_rebuild(key.x, key.y, key.z);
    }
}

void Chunk_Manager::reprioritize_pending_jobs() {
    OC_ZONE("ChunkMgr::reprioritize_pending_jobs");
    // Re-score both not-yet-prepared columns and individual chunk-build tasks. When the player
    // moves, stale individual tasks are released (including their shared prepared context).
    std::vector<Generation_Job> jobs;
    Generation_Job taken;
    while (m_pending_jobs.try_pop(taken)) {
        m_pending_job_count.fetch_sub(1);
        jobs.push_back(std::move(taken));
        taken = Generation_Job{};
    }

    for (Generation_Job& item : jobs) {
        if (auto* column = std::get_if<Chunk_Column_Job>(&item)) {
            std::vector<Chunk_Job> kept;
            kept.reserve(column->chunks.size());
            int column_priority = std::numeric_limits<int>::max();
            for (Chunk_Job& job : column->chunks) {
                const glm::ivec3& p = job.position;
                if (!is_chunk_wanted(p)) {
                    m_requested_chunks.erase(p.x, p.y, p.z);
                    continue;
                }
                job.priority = chunk_job_priority(p.x, p.y, p.z);
                column_priority = std::min(column_priority, job.priority);
                kept.push_back(job);
            }
            if (kept.empty()) continue;
            column->chunks = std::move(kept);
            column->priority = column_priority;
            m_pending_jobs.push(Generation_Job{std::move(*column)}, column_priority);
            m_pending_job_count.fetch_add(1);
        } else if (auto* build = std::get_if<Chunk_Build_Job>(&item)) {
            const glm::ivec3& p = build->job.position;
            if (!is_chunk_wanted(p)) {
                m_requested_chunks.erase(p.x, p.y, p.z);
                continue;
            }
            build->job.priority = chunk_job_priority(p.x, p.y, p.z);
            const int priority = build->job.priority;
            m_pending_jobs.push(Generation_Job{std::move(*build)}, priority);
            m_pending_job_count.fetch_add(1);
        }
    }
}

int Chunk_Manager::mesh_job_priority(const glm::ivec3& position, bool first_mesh,
                                     bool lod_transition, bool urgent) const {
    if (urgent) return 0;

    const int dx = std::abs(position.x - m_player_chunk.x);
    const int dz = std::abs(position.z - m_player_chunk.y);
    const int dy = std::abs(position.y - m_player_chunk_y);
    const int ring = static_cast<int>(view_ring_of(position));
    const int distance_sq = dx * dx + dz * dz + dy * dy * 4;

    // Offset keeps its sign: chunks behind the player must not receive the same
    // directional bonus as chunks in front of the current travel vector.
    float direction_factor = 1.0f;
    const float speed = glm::length(m_player_velocity);
    if (speed > 0.5f && distance_sq > 0) {
        const glm::vec3 offset(
            static_cast<float>(position.x - m_player_chunk.x),
            static_cast<float>(position.y - m_player_chunk_y) * 2.0f,
            static_cast<float>(position.z - m_player_chunk.y));
        const float offset_length_sq = glm::dot(offset, offset);
        if (offset_length_sq > 0.0f) {
            const glm::vec3 scaled_velocity(m_player_velocity.x, m_player_velocity.y * 2.0f,
                                            m_player_velocity.z);
            const glm::vec3 direction = glm::normalize(scaled_velocity);
            const float cosine = glm::dot(offset * glm::inversesqrt(offset_length_sq), direction);
            const float strength = std::clamp(speed / kSpeedFullBias, 0.0f, 1.0f) * 0.75f;
            direction_factor = cosine > 0.0f ? 1.0f - strength * cosine
                                             : 1.0f + strength * 0.5f * -cosine;
        }
    }

    const int within_ring = std::clamp(static_cast<int>(distance_sq * direction_factor), 0, 127);
    const int distance_priority = ring * 128 + within_ring;

    // LOD transitions are the latency-sensitive follow-up to first visibility:
    // they outrank speculative first meshes several rings farther away, while a
    // first mesh in the player's current ring still gets serviced promptly.
    if (lod_transition) return 128 + distance_priority;
    if (first_mesh) return 512 + distance_priority;
    const bool visible = m_visible_chunks.contains(position.x, position.y, position.z);
    return (visible ? 8192 : 16384) + distance_priority;
}

void Chunk_Manager::reprioritize_pending_meshes() {
    OC_ZONE("ChunkMgr::reprioritize_pending_meshes");
    // Главный поток. Снимаем ожидающие задачи, пересчитываем направление/дистанцию и
    // возвращаем их в корзины. Задача, уже взятая worker'ом, сюда не попадёт.
    std::vector<std::unique_ptr<Mesh_Job>> jobs;
    std::unique_ptr<Mesh_Job> taken;
    while (m_pending_mesh_jobs.try_pop(taken)) {
        m_pending_mesh_count.fetch_sub(1);
        jobs.push_back(std::move(taken));
    }
    if (jobs.empty()) return;

    for (std::unique_ptr<Mesh_Job>& job : jobs) {
        if (!job) continue;
        const Chunk* target = get_chunk(job->position.x, job->position.y, job->position.z);
        const bool first_mesh = target && target->get_mesh_version() == 0;
        const bool lod_transition = target && !first_mesh &&
            job->lod_stride != target->get_meshes().lod_stride;
        job->priority = mesh_job_priority(job->position, first_mesh, lod_transition, job->urgent);
        const int priority = job->priority;
        m_pending_mesh_jobs.push(std::move(job), priority);
        m_pending_mesh_count.fetch_add(1);
    }
    wake_workers();
}

void Chunk_Manager::reprioritize_completed_meshes() {
    OC_ZONE("ChunkMgr::reprioritize_completed_meshes");
    // Результат мог завершиться до резкого перемещения игрока. Не позволяем его старому
    // приоритету удерживать GPU hand-off впереди свежих чанков новой области.
    std::vector<std::unique_ptr<Mesh_Result>> results;
    std::unique_ptr<Mesh_Result> taken;
    while (m_completed_mesh_jobs.try_pop(taken)) {
        if (taken) results.push_back(std::move(taken));
    }

    for (std::unique_ptr<Mesh_Result>& result : results) {
        if (!result) continue;
        const Chunk* target = get_chunk(result->position.x, result->position.y, result->position.z);
        const bool same_instance = target && target->get_instance_id() == result->instance_id;
        const bool first_mesh = same_instance && target->get_mesh_version() == 0;
        const bool lod_transition = same_instance && !first_mesh &&
            result->meshes.lod_stride != target->get_meshes().lod_stride;
        result->priority = mesh_job_priority(result->position, first_mesh, lod_transition, result->urgent);
        const int priority = result->priority;
        m_completed_mesh_jobs.push(std::move(result), priority);
    }
}

void Chunk_Manager::request_urgent_mesh_rebuild(int cx, int cy, int cz) {
    OC_ZONE("ChunkMgr::request_urgent_mesh_rebuild");
    Chunk* chunk = get_chunk(cx, cy, cz);
    if (!chunk) return;
    if (m_vulkan_primary && !capture_active()) {
        // Fluid simulation must not flood the interactive lane. Still dirty its
        // border neighbours so the Vulkan feed observes their new revisions.
        if (m_processing_fluid_ticks) chunk->mark_mesh_dirty();
        else chunk->mark_interactive_mesh();
        return;
    }
    if (m_urgent_mesh_set.contains(cx, cy, cz)) return;
    m_urgent_mesh_set.insert(cx, cy, cz);
    m_urgent_mesh_list.push_back({cx, cy, cz});
}

void Chunk_Manager::flush_urgent_mesh_rebuilds() {
    OC_ZONE("ChunkMgr::flush_urgent_mesh_rebuilds");
    if (m_urgent_mesh_list.empty()) return;
    std::vector<glm::ivec3> list;
    list.swap(m_urgent_mesh_list);
    m_urgent_mesh_set.clear();
    for (const glm::ivec3& p : list) enqueue_mesh_rebuild(p.x, p.y, p.z, true);
}

int Chunk_Manager::first_incomplete_ring() {
    constexpr int kAll = std::numeric_limits<int>::max();
    if (m_player_chunk.x == std::numeric_limits<int>::min()) return kAll;
    // Результат меняется только при загрузке/выгрузке чанков, смене чанка игрока или окна.
    if (m_ring_cache_epoch == m_chunk_set_epoch && m_ring_cache_view == m_view_generation &&
        m_ring_cache_half == m_vertical_half && m_ring_cache_inflight == m_requested_chunks.size()) {
        return m_ring_cache_value;
    }
    m_ring_cache_epoch = m_chunk_set_epoch; m_ring_cache_view = m_view_generation;
    m_ring_cache_half = m_vertical_half; m_ring_cache_inflight = m_requested_chunks.size();
    m_ring_cache_value = kAll;
    const int min_cy = Config::world_min_chunk_y, max_cy = Config::world_max_chunk_y;
    const int max_ring = std::max(m_load_radius, m_vertical_half);
    for (int r = 0; r <= max_ring; ++r) {
        const int vy = std::min(r, m_vertical_half);
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                const bool edge_xz = std::max(std::abs(dx), std::abs(dz)) == r;
                if (std::max(std::abs(dx), std::abs(dz)) > m_load_radius) continue;
                for (int dy = -vy; dy <= vy; ++dy) {
                    if (!edge_xz && std::abs(dy) != r) continue;   // внутри оболочки кольца r
                    const int cy = m_player_chunk_y + dy;
                    if (cy < min_cy || cy > max_cy) continue;
                    if (!is_chunk_loaded(m_player_chunk.x + dx, cy, m_player_chunk.y + dz)) return m_ring_cache_value = r;
                }
            }
        }
    }
    return m_ring_cache_value;
}

void Chunk_Manager::enqueue_mesh_rebuild(int cx, int cy, int cz, bool urgent, int lod_stride) {
    OC_ZONE("ChunkMgr::enqueue_mesh_rebuild");
    if (m_vulkan_primary && !capture_active()) return; // Vulkan consumes raw voxel revisions
    const glm::ivec3 position{cx, cy, cz};
    Chunk* target = get_chunk(cx, cy, cz);
    if (!target) {
        return;
    }

    // Чанк целиком из воздуха ничего не рисует (грани на границе рисуют соседи) — задача мешинга
    // с копированием 26 КБ снимка и проходом по воркерам ему не нужна, меш пустой.
    if (!current_capture_clip().active && target->get_blocks().is_uniform() &&
        target->get_blocks().uniform_block() == Block_Types::Air &&
        !m_pending_mesh_rebuilds.contains(cx, cy, cz)) {
        Chunk_Meshes empty_mesh;
        empty_mesh.urgent_update = urgent;
        target->apply_mesh(std::move(empty_mesh));
        return;
    }

    if (m_pending_mesh_rebuilds.contains(cx, cy, cz) && !urgent) {
        // Уже летит задача для этого чанка — не дублируем работу, а просто просим
        // догнать ещё раз свежими данными, когда текущая задача вернётся.
        m_mesh_rebuild_requeue.insert(cx, cy, cz);
        return;
    }
    // Срочная правка при уже летящей задаче: ставим вторую задачу со свежим снимком; результат старой
    // отбросится по номеру (seq), так что устаревший меш не затрёт новый.
    m_pending_mesh_rebuilds.insert(cx, cy, cz);

    Mesh_Job job;
    job.position = position;
    { OC_ZONE("enqueue: snapshot of own grids");
    job.own_blocks = target->get_blocks();
    job.own_light = target->get_light_grid();
    }
    job.generation_id = m_generation_id;
    job.lod_stride = static_cast<uint8_t>(capture_active() ? 1 :
        (lod_stride > 0 ? (lod_stride >= 4 ? 4 : (lod_stride >= 2 ? 2 : 1))
                        : desired_lod_stride(cx, cy, cz, target->get_meshes().lod_stride)));
    // Нужен и для выбора полного/секционного обновления, и для приоритета задачи.
    // При первом меше старого LOD ещё нет, поэтому это не переход LOD.
    const bool first_mesh = target->get_mesh_version() == 0;
    const bool lod_transition = !first_mesh && job.lod_stride != target->get_meshes().lod_stride;
    // Счётчик пометок снимаем вместе со снимком данных: правка после этого момента его изменит.
    job.dirty_epoch = target->get_dirty_epoch();
    job.instance_id = target->get_instance_id();
    job.clip = current_capture_clip();
    job.urgent = urgent;
    job.seq = target->next_mesh_seq();
    // Световой проход: ближний чанк без смены LOD и без жидкости/флоры/форм, у которого грязен только свет.
    // Геометрия (квады на видеокарте) остаётся, пересобирается объём света (см. Chunk::mark_light_dirty).
    const bool geometry_dirty = target->is_geometry_dirty();
    const bool light_candidate = Config::use_gpu_light_volume() && !capture_active() && !urgent &&
        target->is_light_only_dirty() && target->get_mesh_version() != 0 &&
        target->get_meshes().geometry_version != 0 && target->get_meshes().lod_stride == 1 &&
        job.lod_stride == 1 && (target->get_meshes().gpu_kinds & static_cast<uint8_t>(~1u)) == 0u;
    job.light_only = light_candidate;
    const uint8_t all_sections = static_cast<uint8_t>((1u << Config::chunk_section_count) - 1u);
    job.section_update_mask = light_candidate ? 0u : target->get_dirty_section_mask();
    if (!light_candidate && (target->get_mesh_version() == 0 || lod_transition || job.section_update_mask == 0u))
        job.section_update_mask = all_sections;
    job.geometry_version = light_candidate ? target->get_meshes().geometry_version
                                           : Chunk::allocate_geometry_version();
    {
        oc_profiling::Remesh_Counters& rc = oc_profiling::remesh_counters();
        if (job.light_only) rc.light_only.fetch_add(1, std::memory_order_relaxed);
        else if (geometry_dirty) rc.geometry.fetch_add(1, std::memory_order_relaxed);
        else if (target->is_mesh_dirty()) rc.light_baked.fetch_add(1, std::memory_order_relaxed);
        else rc.other.fetch_add(1, std::memory_order_relaxed);
    }

    // Порядок ровно как в комментарии к Mesh_Job: -X, +X, -Y, +Y, -Z, +Z.
    static constexpr glm::ivec3 offsets[6] = {
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
    };
    const Capture_Clip clip = job.clip;
    { OC_ZONE("enqueue: 6 neighbour faces");
    for (int i = 0; i < 6; ++i) {
        const glm::ivec3 npos = position + offsets[i];
        // Область захвата: чанки за её границей могут быть загружены (обычная дальность
        // прорисовки), но для снимка их «нет» — иначе вместо боковой грани среза был бы
        // реальный соседний рельеф.
        if (clip.active && (npos.x < clip.min_cx || npos.x > clip.max_cx ||
                            npos.z < clip.min_cz || npos.z > clip.max_cz)) {
            continue;
        }
        if (const Chunk* neighbor = get_chunk(npos.x, npos.y, npos.z)) {
            Chunk_Block_Face block_face;
            Chunk_Light_Face light_face;
            // Чтение прямо из сеток соседа (без проверок границ Chunk::get_*), а однородные сетки
            // (воздух над землёй, сплошной камень, ровный свет) заполняются целиком без цикла по 1024 клеткам.
            const Chunk_Block_Grid& nb_blocks = neighbor->get_blocks();
            const Chunk_Light_Grid& nb_light = neighbor->get_light_grid();
            const bool blocks_uniform = nb_blocks.is_uniform();
            if (blocks_uniform) block_face.data.fill(static_cast<Block_ID>(nb_blocks.uniform_block()));
            if (nb_light.is_uniform()) light_face.data.fill(nb_light.get(0, 0, 0));
            const bool light_uniform = nb_light.is_uniform();
            if (!blocks_uniform || !light_uniform) {
                // Order of faces: -X,+X,-Y,+Y,-Z,+Z. Metadata are deliberately not read
                // with get_meta() here: it linearly scans the sparse list for every voxel.
                // The face's metadata array stays zero-initialized and is filled from the
                // sparse list in one pass below.
                const auto copy_cell = [&](int x, int y, int z, size_t idx) {
                    if (!blocks_uniform) block_face.data[idx] = static_cast<Block_ID>(nb_blocks.get(x, y, z));
                    if (!light_uniform) light_face.data[idx] = nb_light.get(x, y, z);
                };
                if (i == 0 || i == 1) {
                    const int x = (i == 0) ? Config::chunk_size - 1 : 0;
                    for (int y = 0; y < Config::chunk_height; ++y)
                        for (int z = 0; z < Config::chunk_size; ++z)
                            copy_cell(x, y, z, static_cast<size_t>(y) * Config::chunk_size + z);
                } else if (i == 2 || i == 3) {
                    const int y = (i == 2) ? Config::chunk_height - 1 : 0;
                    for (int z = 0; z < Config::chunk_size; ++z)
                        for (int x = 0; x < Config::chunk_size; ++x)
                            copy_cell(x, y, z, static_cast<size_t>(z) * Config::chunk_size + x);
                } else {
                    const int z = (i == 4) ? Config::chunk_size - 1 : 0;
                    for (int y = 0; y < Config::chunk_height; ++y)
                        for (int x = 0; x < Config::chunk_size; ++x)
                            copy_cell(x, y, z, static_cast<size_t>(y) * Config::chunk_size + x);
                }
            }

            // Один линейный проход по ненулевым метаданным соседнего чанка вместо 1024
            // линейных поисков по одному и тому же массиву. Это устраняет основную часть
            // времени зоны Tracy "enqueue: 6 neighbour faces" на чанках с жидкостями.
            const auto& meta_entries = nb_blocks.meta_entries();
            if (!meta_entries.empty()) {
                for (size_t m = 0; m + 1 < meta_entries.size(); m += 2) {
                    const uint32_t linear = meta_entries[m] & 0x0FFFFFu;
                    const uint8_t value = static_cast<uint8_t>(meta_entries[m + 1]);
                    if (value == 0) continue;
                    const int mx = static_cast<int>(linear % Config::chunk_size);
                    const int mz = static_cast<int>((linear / Config::chunk_size) % Config::chunk_size);
                    const int my = static_cast<int>(linear / (Config::chunk_size * Config::chunk_size));
                    size_t face_index = 0;
                    bool on_face = false;
                    if (i == 0 || i == 1) {
                        on_face = mx == (i == 0 ? Config::chunk_size - 1 : 0);
                        face_index = static_cast<size_t>(my) * Config::chunk_size + mz;
                    } else if (i == 2 || i == 3) {
                        on_face = my == (i == 2 ? Config::chunk_height - 1 : 0);
                        face_index = static_cast<size_t>(mz) * Config::chunk_size + mx;
                    } else {
                        on_face = mz == (i == 4 ? Config::chunk_size - 1 : 0);
                        face_index = static_cast<size_t>(my) * Config::chunk_size + mx;
                    }
                    if (on_face) block_face.meta[face_index] = value;
                }
            }
            job.neighbor_blocks[i] = std::move(block_face);
            job.neighbor_light[i] = std::move(light_face);
        }
    }
    }

    // Рёбра и углы (соседи по диагонали) — для AO. Клетка берётся из загруженного соседа; если его нет,
    // она помечается неизвестной и достаётся генератору в воркере.
    {
        uint64_t copies = 0;
        for (const auto& face : job.neighbor_blocks) copies += face ? 1u : 0u;
        oc_profiling::remesh_counters().face_copies.fetch_add(copies, std::memory_order_relaxed);
    }
    { OC_ZONE("enqueue: ring (AO edges+corners)");
    for (int idx = 0; idx < Chunk_Ring::kSize; ++idx) {
        int x = 0, y = 0, z = 0;
        chunk_ring_coords(idx, x, y, z);
        const int ox = x < 0 ? -1 : (x >= Config::chunk_size ? 1 : 0);
        const int oy = y < 0 ? -1 : (y >= Config::chunk_height ? 1 : 0);
        const int oz = z < 0 ? -1 : (z >= Config::chunk_size ? 1 : 0);
        const glm::ivec3 npos = position + glm::ivec3(ox, oy, oz);
        if (clip.active && (npos.x < clip.min_cx || npos.x > clip.max_cx ||
                            npos.z < clip.min_cz || npos.z > clip.max_cz)) {
            job.ring_blocks[idx] = 0;   // за границей захвата — воздух, как и в грани
            job.ring_valid[idx] = true;
            continue;
        }
        if (const Chunk* neighbor = get_chunk(npos.x, npos.y, npos.z)) {
            job.ring_blocks[idx] = static_cast<Block_ID>((neighbor->get_block(
                x - ox * Config::chunk_size, y - oy * Config::chunk_height, z - oz * Config::chunk_size)));
            job.ring_valid[idx] = true;
        }
    }
    }

    job.priority = mesh_job_priority(position, first_mesh, lod_transition, urgent);

    const int priority = job.priority;
    { OC_ZONE("enqueue: push job + wake workers");
    m_pending_mesh_jobs.push(std::make_unique<Mesh_Job>(std::move(job)), priority);
    m_pending_mesh_count.fetch_add(1);
    wake_workers();
    }
}

bool Chunk_Manager::is_chunk_wanted(const glm::ivec3& position) const {
    // Во время захвата нужны только чанки плана, обычное окно вокруг игрока не действует.
    if (capture_active()) {
        return capture_plan_contains(position);
    }
    if (m_player_chunk.x == std::numeric_limits<int>::min()) {
        return true;
    }

    // Outside procedural terrain, permit chunks immediately around a player
    // (building above the End/Nether) and any previously saved construction.
    // Otherwise keep the vast empty vertical space out of the streaming queue.
    if (!dimension_chunk_y_may_contain_terrain(m_world_generator, position.y) &&
        std::abs(position.y - m_player_chunk_y) > 1) {
        const auto region = Region_File::get(m_world_file.get_region_path(m_generation_folder));
        if (!region || !m_chunk_io->has_saved(region, Region_File::Key{position.x, position.y, position.z}))
            return false;
    }
    const int dx = std::abs(position.x - m_player_chunk.x);
    const int dz = std::abs(position.z - m_player_chunk.y);
    const int dy = std::abs(position.y - m_player_chunk_y);
    return Chunk_Stream_Window::wanted(m_load_radius, m_vertical_half, dx, dy, dz);
}

void Chunk_Manager::set_load_radius(int radius) {
    const int clamped = std::clamp(radius, Config::render_distance_min,
                                   Config::render_distance_max);
    if (clamped == m_load_radius) return;
    cancel_all_gpu_promotions();
    m_load_radius = clamped;
    m_next_gpu_visual_retry = {};
    m_gpu_cpu_handoff_dirty=false;

    // Сбрасываем запомненную позицию игрока, чтобы update_player_position на
    // следующем кадре гарантированно пересчитал и загрузку, и выгрузку под новый
    // радиус, а не решил, что "игрок не сменил чанк, делать нечего".
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
}

void Chunk_Manager::set_gpu_generation_cpu_radius(int radius) {
    const int clamped = Visual_Render_Distance::clamp(radius);
    if (clamped == m_gpu_generation_cpu_radius) return;
    m_gpu_generation_cpu_radius = clamped;
    m_next_gpu_visual_retry = {};
    m_gpu_cpu_handoff_dirty=false;
    prune_gpu_generation_claims();
    // The CPU/GPU boundary changed without moving the player. Rebuild the
    // request window on the next update without invalidating resident chunks.
    m_column_backlog_generation = 0;
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
}

void Chunk_Manager::load_around(int player_cx, int player_cz) {
    OC_ZONE("ChunkMgr::load_around");
    const size_t cap = max_inflight_chunks();
    const size_t inflight = m_requested_chunks.size();
    int min_cy = std::max(Config::world_min_chunk_y, m_player_chunk_y - m_vertical_half);
    int max_cy = std::min(Config::world_max_chunk_y, m_player_chunk_y + m_vertical_half);
    // Preserve the full vertical world, including edits outside the natural
    // terrain height of Nether/End. The loader selectively skips only empty,
    // never-saved chunks that are not within one layer of the player.

    const bool backlog_matches =
        m_column_backlog_center.x == player_cx && m_column_backlog_center.y == player_cz &&
        m_column_backlog_radius == m_load_radius &&
        m_column_backlog_vertical_half == m_vertical_half &&
        m_column_backlog_min_cy == min_cy && m_column_backlog_max_cy == max_cy &&
        m_column_backlog_generation == m_generation_id;

    // Build and sort the window only when its key changes. Follow-up calls merely
    // drain this queue; they never rescan thousands of already-known columns.
    if (!backlog_matches) {
        m_column_load_backlog.clear();
        m_column_load_backlog_cursor = 0;
        m_column_backlog_center = {player_cx, player_cz};
        m_column_backlog_radius = m_load_radius;
        m_column_backlog_vertical_half = m_vertical_half;
        m_column_backlog_min_cy = min_cy;
        m_column_backlog_max_cy = max_cy;
        m_column_backlog_generation = m_generation_id;

        std::vector<Chunk_Column_Job> columns;
        columns.reserve(static_cast<size_t>((m_load_radius * 2 + 1) * (m_load_radius * 2 + 1)));
        const bool finite_dimension = m_world_generator &&
            (m_world_generator->get_dimension().terrain == Terrain_Mode::Nether ||
             m_world_generator->get_dimension().terrain == Terrain_Mode::End);
        const auto region = finite_dimension
            ? Region_File::get(m_world_file.get_region_path(m_generation_folder))
            : std::shared_ptr<Region_File>{};
        for (int cx = player_cx - m_load_radius; cx <= player_cx + m_load_radius; ++cx) {
            for (int cz = player_cz - m_load_radius; cz <= player_cz + m_load_radius; ++cz) {
                Chunk_Column_Job column;
                column.chunk_x = cx;
                column.chunk_z = cz;
                column.generation_id = m_generation_id;
                column.priority = std::numeric_limits<int>::max();
                column.chunks.reserve(static_cast<size_t>(max_cy - min_cy + 1));
                // A square column uses every Y section in the configured Y band,
                // including distant mountain peaks (no horizontal ring taper).
                for (int cy = min_cy; cy <= max_cy; ++cy) {
                    if (!dimension_chunk_y_may_contain_terrain(m_world_generator, cy) &&
                        std::abs(cy - m_player_chunk_y) > 1 &&
                        (!region || !m_chunk_io->has_saved(region, Region_File::Key{cx, cy, cz}))) {
                        continue;
                    }
                    if (is_chunk_loaded(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
                        cpu_generation_excluded({cx,cy,cz})) continue;
                    const int priority = chunk_job_priority(cx, cy, cz);
                    column.chunks.push_back({{cx, cy, cz}, m_generation_id, priority});
                    column.priority = std::min(column.priority, priority);
                }
                if (!column.chunks.empty()) columns.push_back(std::move(column));
            }
        }

        std::sort(columns.begin(), columns.end(), [](const Chunk_Column_Job& a, const Chunk_Column_Job& b) {
            if (a.priority != b.priority) return a.priority < b.priority;
            if (a.chunk_x != b.chunk_x) return a.chunk_x < b.chunk_x;
            return a.chunk_z < b.chunk_z;
        });
        // The CPU backlog can be blocked by its own inflight cap for seconds.
        // Build a separate near-first GPU worklist once per view window. A
        // generation-claim cancellation may rebuild the CPU list, but must NOT
        // rewind this cursor and starve outer GPU columns indefinitely.
        const bool gpu_window_changed =
            m_gpu_visual_center.x != player_cx || m_gpu_visual_center.y != player_cz ||
            m_gpu_visual_center_y != m_player_chunk_y ||
            m_gpu_visual_radius != m_load_radius ||
            m_gpu_visual_cpu_radius != m_gpu_generation_cpu_radius ||
            m_gpu_visual_vertical_half != m_vertical_half ||
            m_gpu_visual_generation != m_generation_id;
        if(gpu_window_changed){
            // Carry the fair scan forward by POSITION when this moving window
            // overlaps the previous one. The main cursor still starts at the
            // new nearest section. Without the second cursor, rapid flight can
            // reset every scan before its outer entries are ever considered.
            const size_t previousFairCursor=m_gpu_visual_fair_cursor;
            const bool hadFairPosition=m_gpu_visual_generation==m_generation_id &&
                previousFairCursor<m_gpu_visual_backlog.size();
            const glm::ivec3 previousFairPosition=hadFairPosition
                ? m_gpu_visual_backlog[previousFairCursor] : glm::ivec3{};
            m_gpu_visual_center={player_cx,player_cz};
            m_gpu_visual_center_y=m_player_chunk_y;
            m_gpu_visual_radius=m_load_radius;
            m_gpu_visual_cpu_radius=m_gpu_generation_cpu_radius;
            m_gpu_visual_vertical_half=m_vertical_half;
            m_gpu_visual_generation=m_generation_id;
            m_gpu_visual_cursor=0;
            m_next_gpu_visual_retry={};
            m_gpu_visual_backlog.clear();
            const auto window=gpu_world_window();
            // Include CURRENTLY resident CPU chunks as well as missing ones.
            // After reducing the ordinary radius, unload_distant() retires CPU
            // mirrors gradually. A list built only from missing CPU chunks
            // would permanently miss those newly released positions.
            // Keep Y sections of one X/Z column adjacent. The owned Vulkan
            // producer certifies a *column* in one base pass; an individually
            // sorted section list interleaved dozens of different columns,
            // defeating the 8-slot preparation coalescer and region cache.
            // The best section still determines which COLUMN comes first.
            struct Prioritized {glm::ivec3 position;int priority;};
            struct ColumnSpan {size_t first,last;int priority,cx,cz;};
            std::vector<Prioritized> candidates;
            std::vector<ColumnSpan> columnSpans;
            candidates.reserve(static_cast<size_t>(Gpu_World_Streaming::requestedGpuSlots(window)));
            const size_t side=static_cast<size_t>(m_load_radius*2+1);
            columnSpans.reserve(side*side);
            for(int cx=player_cx-m_load_radius;cx<=player_cx+m_load_radius;++cx)
                for(int cz=player_cz-m_load_radius;cz<=player_cz+m_load_radius;++cz){
                    const size_t columnFirst=candidates.size();
                    int columnPriority=std::numeric_limits<int>::max();
                    for(int cy=min_cy;cy<=max_cy;++cy){
                        if(!Gpu_World_Streaming::candidate(window,cx,cy,cz) ||
                           (!dimension_chunk_y_may_contain_terrain(m_world_generator,cy) &&
                            std::abs(cy-m_player_chunk_y)>1))continue;
                        const int priority=chunk_job_priority(cx,cy,cz);
                        candidates.push_back({{cx,cy,cz},priority});
                        columnPriority=std::min(columnPriority,priority);
                    }
                    if(columnFirst==candidates.size())continue;
                    // The original full-section sort becomes expensive with a
                    // constant-height X/Z square. Sort the at-most-41 Y entries
                    // locally and sort only the ~side^2 columns globally.
                    auto first=candidates.begin()+static_cast<std::ptrdiff_t>(columnFirst);
                    auto last=candidates.end();
                    std::sort(first,last,[](const Prioritized& a,const Prioritized& b){
                        if(a.priority!=b.priority)return a.priority<b.priority;
                        return a.position.y<b.position.y;
                    });
                    columnSpans.push_back({columnFirst,candidates.size(),columnPriority,cx,cz});
                }
            // Keep near columns in their exact existing priority order. In
            // the far ring, group columns within bounded four-ring bands by
            // 256x256-block region: this improves reuse of the costly GPU
            // hydrology cache without starving nearby visible terrain.
            std::sort(columnSpans.begin(),columnSpans.end(),
                [player_cx,player_cz](const ColumnSpan& a,const ColumnSpan& b){
                    const int ar=GpuRegionStreamingOrder::ring(a.cx,a.cz,player_cx,player_cz);
                    const int br=GpuRegionStreamingOrder::ring(b.cx,b.cz,player_cx,player_cz);
                    if(ar<=GpuRegionStreamingOrder::nearRadius && br<=GpuRegionStreamingOrder::nearRadius){
                        if(a.priority!=b.priority)return a.priority<b.priority;
                        if(a.cx!=b.cx)return a.cx<b.cx;
                        return a.cz<b.cz;
                    }
                    return GpuRegionStreamingOrder::key(a.cx,a.cz,a.priority,player_cx,player_cz)
                         < GpuRegionStreamingOrder::key(b.cx,b.cz,b.priority,player_cx,player_cz);
                });
            m_gpu_visual_backlog.reserve(candidates.size());
            for(const auto& column:columnSpans)
                for(size_t i=column.first;i<column.last;++i)
                    m_gpu_visual_backlog.push_back(candidates[i].position);
            m_gpu_visual_fair_cursor=GpuVisualScanPolicy::clampCursor(
                previousFairCursor,m_gpu_visual_backlog.size());
            if(hadFairPosition){
                for(size_t i=0;i<m_gpu_visual_backlog.size();++i){
                    const auto& next=m_gpu_visual_backlog[i];
                    if(next.x==previousFairPosition.x && next.y==previousFairPosition.y &&
                       next.z==previousFairPosition.z){
                        m_gpu_visual_fair_cursor=i;
                        break;
                    }
                }
            } else if(!m_gpu_visual_backlog.empty()) {
                // On the very first scan, begin secondary exploration beyond
                // the priority frontier rather than duplicate its first entry.
                m_gpu_visual_fair_cursor=m_gpu_visual_backlog.size()/2;
            }
        }
        m_column_load_backlog = std::move(columns);
    }

    if (inflight >= cap) {
        m_load_backlog = m_column_load_backlog_cursor < m_column_load_backlog.size();
        return;
    }

    ChunkLoadScanBudget cpuBudget(cap - inflight);
    const auto gpu_window = gpu_world_window();
    const auto gpu_region=m_vulkan_primary
        ? Region_File::get(m_world_file.get_region_path(m_generation_folder))
        : std::shared_ptr<Region_File>{};
    while (m_column_load_backlog_cursor < m_column_load_backlog.size() &&
           cpuBudget.available()) {
        Chunk_Column_Job& column = m_column_load_backlog[m_column_load_backlog_cursor];
        if (column.chunks.empty()) {
            ++m_column_load_backlog_cursor;
            continue;
        }

        // CPU handles only the ordinary near radius (plus the one-chunk guard).
        // Requests in the extended visual ring must be admitted by the GPU
        // owner; a full GPU queue must NEVER redirect all those chunks to the
        // CPU and defeat the purpose of the visual-distance slider.
        const size_t take = cpuBudget.take(column.chunks.size());
        std::vector<Chunk_Job> cpu_batch;
        cpu_batch.reserve(take);
        size_t consumed = 0;
        for (; consumed < take; ++consumed) {
            const auto& job = column.chunks[consumed];
            const auto& p = job.position;
            const bool gpu_ring = m_vulkan_primary &&
                Gpu_World_Streaming::candidate(gpu_window,p.x,p.y,p.z);
            if (!gpu_ring) {
                cpu_batch.push_back(job);
                continue;
            }
            if (cpu_generation_excluded(p)) continue; // already claimed or promoting
            // Never hand saved player edits to procedural GPU generation.
            // The ordinary loader must restore them even in a far visual ring.
            if (gpu_region && m_chunk_io->has_saved(gpu_region,Region_File::Key{p.x,p.y,p.z})) {
                cpu_batch.push_back(job);
                continue;
            }
            std::error_code ec;
            const bool legacy = std::filesystem::exists(m_world_file.get_legacy_chunk_path(
                p.x,p.y,p.z,m_generation_folder),ec);
            if (!ec && legacy) {
                cpu_batch.push_back(job);
                continue;
            }
            // Unmodified far sections are handled by pump_gpu_visual_streaming()
            // regardless of the CPU inflight cap. Never block the CPU loader
            // behind a saturated GPU preparation queue.
            continue;
        }
        if (consumed == 0) break;
        if (!cpu_batch.empty()) enqueue_chunk_column_load(column.chunk_x,column.chunk_z,cpu_batch);
        column.chunks.erase(column.chunks.begin(),
                            column.chunks.begin() + static_cast<std::ptrdiff_t>(consumed));
        // This charges only actual CPU jobs, never skipped GPU candidates.
        cpuBudget.consume(consumed, cpu_batch.size());
        if (column.chunks.empty()) ++m_column_load_backlog_cursor;
    }

    m_load_backlog = m_column_load_backlog_cursor < m_column_load_backlog.size();
    if (!m_load_backlog) {
        m_column_load_backlog.clear();
        m_column_load_backlog_cursor = 0;
    }
}

void Chunk_Manager::unload_distant(int center_cx, int center_cz, int max_distance) {
    OC_ZONE("ChunkMgr::unload_distant");
    // Two separate limits: visual distance determines what remains visible,
    // ordinary distance determines what remains in CPU memory. Previously
    // lowering ordinary distance left *all* old CPU chunks inside visual range,
    // so it looked as though GPU generation worked only after CPU preloading.
    struct Far { glm::ivec3 key; int ring; bool gpuHandoff=false; };
    auto farther = [](const Far& a, const Far& b) { return a.ring > b.ring; };
    const auto gpuWindow=gpu_world_window();
    const bool gpuProducerAvailable=bool(m_gpu_generation_producer) && m_vulkan_primary &&
        m_promotion_tracking_safe && m_promotion_storage_bound;
    const auto region=gpuProducerAvailable
        ? Region_File::get(m_world_file.get_region_path(m_generation_folder))
        : std::shared_ptr<Region_File>{};
    const size_t max_per_frame=m_chunks.size()>20000?192u:32u;
    std::vector<Far> farthest;
    farthest.reserve(max_per_frame);
    size_t distant_count=0;
    m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
        const int64_t dx=Gpu_World_Streaming::axisDistance(key.x,center_cx);
        const int64_t dz=Gpu_World_Streaming::axisDistance(key.z,center_cz);
        const int64_t dy=Gpu_World_Streaming::axisDistance(key.y,m_player_chunk_y);
        const int64_t ring_xz=std::max(dx,dz);
        const int allowed_y=std::max(m_vertical_half,m_vertical_normal);
        // Preserve the same Y extent across the X/Z square while unloading.
        // The extra layer is guard/hysteresis, not a distance-dependent taper.
        const int keep_y=allowed_y+1;
        const bool withinVisual=dx<=max_distance && dz<=max_distance && dy<=keep_y;
        bool gpuHandoff=false;
        if(withinVisual){
            if(!gpuProducerAvailable || !gpu_generation_candidate(key))return;
            // Saved data might contain player edits and must be restored by
            // the CPU until a save-aware GPU import path is implemented.
            const bool saved=region && m_chunk_io->has_saved(region,
                Region_File::Key{key.x,key.y,key.z});
            if(!Gpu_Visual_Cpu_Retirement::eligible(gpuWindow,key.x,key.y,key.z,
                                                   gpuProducerAvailable,chunk->is_modified(),saved))return;
            gpuHandoff=true;
        }
        ++distant_count;
        const Far candidate{key,int(std::min<int64_t>(std::max({dx,dz,dy*4}),
                    std::numeric_limits<int>::max())),gpuHandoff};
        if(farthest.size()<max_per_frame){
            farthest.push_back(candidate);
            std::push_heap(farthest.begin(),farthest.end(),farther);
        }else if(candidate.ring>farthest.front().ring){
            std::pop_heap(farthest.begin(),farthest.end(),farther);
            farthest.back()=candidate;
            std::push_heap(farthest.begin(),farthest.end(),farther);
        }
    });

    m_unload_backlog=distant_count>farthest.size();
    for(const Far& far:farthest){
        // unload_chunk saves modified data and queues Vulkan stream eviction.
        // This path is restricted to never-modified, never-saved CPU chunks.
        unload_chunk(far.key.x,far.key.y,far.key.z);
        m_gpu_cpu_handoff_dirty|=far.gpuHandoff;
    }
    // Once the stale CPU outer ring is drained, rebuild *once* to let GPU
    // claim missing positions. Rebuilding a 48-chunk square on each of hundreds
    // of per-frame retire batches would be extremely expensive.
    if(m_gpu_cpu_handoff_dirty && !m_unload_backlog){
        m_column_backlog_generation=0;
        m_load_backlog=true;
        m_gpu_cpu_handoff_dirty=false;
    }
}

void Chunk_Manager::update_player_position(float player_x, float player_y, float player_z) {
    OC_ZONE("ChunkMgr::update_player_position");
    // Пока идёт захват области, загрузкой управляет pump_capture_region().
    if (capture_active()) return;

    // Скорость игрока: разность позиций за кадр, сглаженная. Длинная пауза (окно неактивно,
    // телепорт) сбрасывает скорость, чтобы не выстрелить огромным вектором.
    const auto now = std::chrono::steady_clock::now();
    const glm::vec3 pos{player_x, player_y, player_z};
    if (m_has_last_pos) {
        const float dt = std::chrono::duration<float>(now - m_last_pos_time).count();
        if (dt > 0.5f) {
            m_player_velocity = glm::vec3(0.0f);
        } else if (dt > 1e-4f) {
            const glm::vec3 raw = (pos - m_last_player_pos) / dt;
            m_player_velocity = glm::mix(m_player_velocity, raw, 0.3f);
        }
    }
    m_last_player_pos = pos;
    m_last_pos_time = now;
    m_has_last_pos = true;

    flush_urgent_mesh_rebuilds();
    collect_finished_chunks();
    collect_finished_mesh_jobs();

    const int player_cx = static_cast<int>(std::floor(player_x / Config::chunk_size));
    const int player_cz = static_cast<int>(std::floor(player_z / Config::chunk_size));
    const int player_cy = static_cast<int>(std::floor(player_y / Config::chunk_height));

    m_gpu_player_x.store(player_cx, std::memory_order_relaxed);
    m_gpu_player_z.store(player_cz, std::memory_order_relaxed);
    const bool horizontal_changed = player_cx != m_player_chunk.x || player_cz != m_player_chunk.y;
    const bool vertical_changed = player_cy != m_player_chunk_y;
    const bool window_changed = update_vertical_window();
    if (!horizontal_changed && !vertical_changed && !window_changed) {
        // Пока игрок остаётся в той же чанковой области, пересчёт приоритетов не нужен:
        // очередь уже отсортирована по последней позиции игрока. Раньше каждые 120 мс
        // главный поток целиком вынимал и заново вставлял все задания мешинга — это
        // раздувало update_player_position и не меняло фактическую ближайшую цель.
        if (m_unload_backlog) unload_distant(m_player_chunk.x, m_player_chunk.y, m_load_radius);
        // Очередь могла освободиться: доливаем то, что не влезло при прошлом запросе.
        if (m_load_backlog && m_requested_chunks.size() < max_inflight_chunks()) {
            load_around(m_player_chunk.x, m_player_chunk.y);
        }
        pump_gpu_visual_streaming();
        rebuild_dirty_chunks();
        return;
    }

    m_player_chunk = {player_cx, player_cz};
    m_player_chunk_y = player_cy;
    prune_gpu_generation_claims();
    for(auto& p:m_promotions) if(p.ticket && !is_chunk_wanted(p.position))
        cancel_gpu_chunk_promotion(p.ticket);
    refresh_view_rings();
    prewarm_generation_regions_near_player();

    // Очередь пересортировывается по новой позиции до постановки новых задач: ближайшие к игроку
    // чанки всегда идут первыми, а дальние задачи, оставшиеся позади, снимаются.
    reprioritize_pending_jobs();
    reprioritize_pending_meshes();
    reprioritize_completed_meshes();
    m_last_mesh_reprioritize_time = now;
    unload_distant(player_cx, player_cz, m_load_radius);
    load_around(player_cx, player_cz);
    pump_gpu_visual_streaming();
    rebuild_dirty_chunks();
}

// Both worker arrivals and GPU promotion use the same registration path.
void Chunk_Manager::register_arrived_chunk(Chunk_Result result) {
    result.chunk->set_chunk_manager(this);
    result.chunk->set_texture_atlas(m_texture_atlas);
    // insert_or_assign возвращает указатель на только что вставленный чанк напрямую —
    // не нужен повторный get_chunk() (отдельный поиск в таблице) сразу после вставки,
    // как было раньше.
    Chunk* new_chunk = nullptr;
    {
        OC_ZONE("apply: insert chunk into table");
        new_chunk = m_chunks.insert_or_assign(result.position.x, result.position.y,
                                              result.position.z, std::move(result.chunk));
    }
    new_chunk->set_view_ring(view_ring_of(result.position), m_view_generation);
    set_hopper_chunk_active(result.position.x, result.position.y, result.position.z, true);

    // The first mesh is latency-critical: schedule it immediately. Only resident
    // neighbour snapshots are used; missing neighbours are air. On arrival, a
    // neighbour with geometry touching either side of the contact schedules a remesh.
    if (new_chunk->get_mesh_version() == 0) {
        new_chunk->mark_mesh_dirty();
        enqueue_mesh_rebuild(result.position.x, result.position.y, result.position.z);
    }
    ++m_chunk_set_epoch;
    queue_sunlight_rebuild(result.position.x, result.position.z);

    // Discover light emitters and active liquid boundaries without allocating a
    // 65K-entry temporary vector for every incoming chunk. The registry exposes compact
    // ID-indexed tables, so the hot voxel loop performs only byte lookups.
    {
{ OC_ZONE("apply: light/liquid scan of new chunk");
        const Block_Registry& registry = Block_Registry::get_instance();
        const uint8_t* emission = registry.light_emission_table();
        const uint8_t* liquid = registry.liquid_table();
        const uint8_t* fluid_passable = registry.fluid_passable_table();
        const uint16_t* fluid_delay = registry.fluid_tick_delay_table();
        const size_t id_capacity = registry.id_capacity();

        bool has_interesting_blocks = false;
        for (const Block_ID id : new_chunk->get_blocks().palette()) {
            if (static_cast<size_t>(id) < id_capacity && (emission[id] > 0 || liquid[id] != 0u)) {
                has_interesting_blocks = true;
                break;
            }
        }

        std::vector<uint16_t> found_sources;
        if (has_interesting_blocks) {
            static thread_local std::array<Block_ID, Chunk_Block_Grid::voxel_count> flat;
            new_chunk->get_blocks().unpack(flat.data());
            const int base_x = result.position.x * Config::chunk_size;
            const int base_y = result.position.y * Config::chunk_height;
            const int base_z = result.position.z * Config::chunk_size;
            static constexpr glm::ivec3 k_open_side[5] = {
                {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}
            };
            // Клетка за границей чанка читается только из УЖЕ загруженного соседа. Раньше здесь был
            // get_block_world(), а он для незагруженного чанка считает блок через генератор мира (шум на
            // каждую клетку, на главном потоке): при полёте у края загруженной области чанк с водой на
            // границе давал спайки кадра в 370-720 мс (зона "apply: light/liquid scan of new chunk").
            // Нет соседа — считаем клетку воздухом: водяная клетка просто один раз тикнет в симуляторе
            // жидкости (tick_cell сам проверит реальных соседей через read_cell), лишняя работа мала.
            const auto local_block_id = [&](int x, int y, int z) -> Block_ID {
                if (x >= 0 && x < Config::chunk_size && y >= 0 && y < Config::chunk_height &&
                    z >= 0 && z < Config::chunk_size) {
                    const size_t index = (static_cast<size_t>(y) * Config::chunk_size + z) * Config::chunk_size + x;
                    return flat[index];
                }
                const int ox = x < 0 ? -1 : (x >= Config::chunk_size ? 1 : 0);
                const int oy = y < 0 ? -1 : (y >= Config::chunk_height ? 1 : 0);
                const int oz = z < 0 ? -1 : (z >= Config::chunk_size ? 1 : 0);
                const Chunk* neighbor = get_chunk(result.position.x + ox, result.position.y + oy,
                                                  result.position.z + oz);
                if (!neighbor) return static_cast<Block_ID>(Block_Types::Air);
                return static_cast<Block_ID>(neighbor->get_block(
                    x - ox * Config::chunk_size, y - oy * Config::chunk_height, z - oz * Config::chunk_size));
            };

            size_t i = 0;
            for (int ly = 0; ly < Config::chunk_height; ++ly) {
                for (int lz = 0; lz < Config::chunk_size; ++lz) {
                    for (int lx = 0; lx < Config::chunk_size; ++lx, ++i) {
                        const Block_ID id = flat[i];
                        if (static_cast<size_t>(id) >= id_capacity) continue;
                        if (emission[id] > 0u) {
                            found_sources.push_back(light_source_index(lx, ly, lz));
                        }
                        if (liquid[id] == 0u) continue;

                        for (const glm::ivec3& d : k_open_side) {
                            const Block_ID neighbor_id = local_block_id(lx + d.x, ly + d.y, lz + d.z);
                            const bool can_receive = neighbor_id == static_cast<Block_ID>(Block_Types::Air) ||
                                static_cast<size_t>(neighbor_id) >= id_capacity || fluid_passable[neighbor_id] != 0u;
                            if (can_receive) {
                                m_fluids.schedule({base_x + lx, base_y + ly, base_z + lz},
                                    std::max<uint16_t>(fluid_delay[id], uint16_t{1}));
                                break;
                            }
                        }
                    }
                }
            }
        }
        if (found_sources.empty()) m_light_sources.erase(result.position);
        else m_light_sources[result.position] = std::move(found_sources);
        m_chunks_pending_block_light.push_back(result.position);
    }
}

    // Чанк с текущей водой (метаданные жидкости хранятся только у течений): тики
    // не сохраняются, поэтому назначаем их заново — иначе течение, оставшееся без источника
    // до выгрузки, так и висело бы в воздухе.
    if (new_chunk->get_blocks().has_meta()) {
        const int base_x = result.position.x * Config::chunk_size;
        const int base_y = result.position.y * Config::chunk_height;
        const int base_z = result.position.z * Config::chunk_size;
        const auto& entries = new_chunk->get_blocks().meta_entries();   // плотный: [индекс, значение, ...]
        for (size_t k = 0; k + 1 < entries.size(); k += 2) {
            const int index = static_cast<int>(entries[k] & 0x0FFFFFu);
            (void)entries[k + 1];
            const int x = index % Config::chunk_size;
            const int z = (index / Config::chunk_size) % Config::chunk_size;
            const int y = index / (Config::chunk_size * Config::chunk_size);
            const Block_Types block = new_chunk->get_block(x, y, z);
            if (get_block_props(block).state == Block_State::Liquid) {
                m_fluids.schedule({base_x + x, base_y + y, base_z + z},
                                  get_block_props(block).fluid_tick_delay);
            }
        }
    }

    // A newly loaded chunk changes the true border seen by *both* chunks. The old
    // optimization checked only the new chunk. When it arrived as uniform air (or its
    // contacting face was air) an already resident neighbour wasn't remeshed, even if
    // that neighbour had visible geometry along the contact. In particular, a first
    // mesh built while the neighbour was absent could keep incorrect border faces.
    // Check both sides of each shared face/edge/corner, skipping genuinely empty pairs.
if (!m_vulkan_primary || capture_active()) { OC_ZONE("apply: mark affected neighbours dirty");
    const Chunk_Block_Grid& new_blocks = new_chunk->get_blocks();
    const bool new_is_air = new_blocks.is_uniform() &&
                            new_blocks.uniform_block() == Block_Types::Air;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if ((dx | dy | dz) == 0) continue;
                Chunk* neighbor = get_chunk(result.position.x + dx, result.position.y + dy,
                                            result.position.z + dz);
                if (!neighbor) continue;
                const Chunk_Block_Grid& old_blocks = neighbor->get_blocks();
                if (new_is_air && old_blocks.is_uniform() &&
                    old_blocks.uniform_block() == Block_Types::Air) continue;

                const int x0 = dx == 0 ? 0 : (dx < 0 ? 0 : Config::chunk_size - 1);
                const int x1 = dx == 0 ? Config::chunk_size - 1 : x0;
                const int y0 = dy == 0 ? 0 : (dy < 0 ? 0 : Config::chunk_height - 1);
                const int y1 = dy == 0 ? Config::chunk_height - 1 : y0;
                const int z0 = dz == 0 ? 0 : (dz < 0 ? 0 : Config::chunk_size - 1);
                const int z1 = dz == 0 ? Config::chunk_size - 1 : z0;
                bool touching_geometry = false;
                for (int y = y0; y <= y1 && !touching_geometry; ++y) {
                    for (int z = z0; z <= z1 && !touching_geometry; ++z) {
                        for (int x = x0; x <= x1; ++x) {
                            // A neighbour's corresponding face is on the opposite side;
                            // for zero-offset axes, the same local coordinate is used.
                            const int nx = dx == 0 ? x : Config::chunk_size - 1 - x;
                            const int ny = dy == 0 ? y : Config::chunk_height - 1 - y;
                            const int nz = dz == 0 ? z : Config::chunk_size - 1 - z;
                            if ((!new_is_air && new_blocks.get(x, y, z) != Block_Types::Air) ||
                                old_blocks.get(nx, ny, nz) != Block_Types::Air) {
                                touching_geometry = true;
                                break;
                            }
                        }
                    }
                }
                if (touching_geometry) neighbor->mark_mesh_dirty();
            }
        }
    }

    // Небесный свет приходит вместе с чанком (init_chunk_sky_light), поэтому recompute_sky_lighting его уже не
    // меняет и не помечает соседей: меши соседей брали у общей грани нулевой свет, пока этого чанка не было.
    // Помечаем здесь: каждый загруженный сосед, на чью грань падает свет нового чанка, пересоберёт свет.
    if (!m_vulkan_primary || capture_active()) {
        static constexpr glm::ivec3 kFaceOffset[6] = {
            {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
        };
        const Chunk_Light_Grid& new_light = new_chunk->get_light_grid();
        for (int face = 0; face < 6; ++face) {
            Chunk* neighbor = get_chunk(result.position.x + kFaceOffset[face].x,
                                        result.position.y + kFaceOffset[face].y,
                                        result.position.z + kFaceOffset[face].z);
            if (neighbor && light_face_nonzero(new_light, face)) neighbor->mark_light_dirty();
        }
    }
}
}

bool Chunk_Manager::promotion_reserved(const glm::ivec3& position) const {
    return std::any_of(m_promotions.begin(),m_promotions.end(),[&](const auto& p){
        return p.ticket!=0 && p.position==position;
    });
}

uint64_t Chunk_Manager::allocate_promotion_ticket() noexcept {
    auto old=s_promotion_ticket.load(std::memory_order_relaxed);
    while(old!=UINT64_MAX) {
        if(s_promotion_ticket.compare_exchange_weak(old,old+1,std::memory_order_relaxed))return old+1;
    }
    return 0;
}

bool Chunk_Manager::cpu_generation_excluded(const glm::ivec3& position) const {
    return (!m_gpu_chunk_claims.empty() && m_gpu_chunk_claims.contains(position)) ||
        promotion_reserved(position);
}

bool Chunk_Manager::promotion_eligible(const glm::ivec3& p) {
    // The normal loader and view-ring arithmetic require a known player origin.
    if (!m_promotion_tracking_safe || !m_promotion_storage_bound ||
        !m_vulkan_primary || m_stop_workers || !m_world_generator || capture_active() ||
        m_player_chunk.x==std::numeric_limits<int>::min() ||
        p.y<Config::world_min_chunk_y || p.y>Config::world_max_chunk_y) return false;
    const auto safe=[](int v){const int64_t base=int64_t(v)*Config::chunk_size;
        return base>std::numeric_limits<int>::min() &&
            base+Config::chunk_size<=std::numeric_limits<int>::max();};
    if (!safe(p.x)||!safe(p.z)||is_chunk_loaded(p.x,p.y,p.z)||
        m_requested_chunks.contains(p.x,p.y,p.z)||!is_chunk_wanted(p)) return false;
    // A procedural GPU source must never overwrite a previously saved chunk.
    // has_saved includes the pending writer queue. Legacy saves are also protected.
    const auto region=Region_File::get(m_world_file.get_region_path(m_generation_folder));
    if (!region || !m_chunk_io->confirm_unsaved(region,{p.x,p.y,p.z})) return false;
    std::error_code ec;
    const bool legacy=std::filesystem::exists(m_world_file.get_legacy_chunk_path(
        p.x,p.y,p.z,m_generation_folder),ec);
    return !legacy && !ec;
}

void Chunk_Manager::set_gpu_generation_producer(int cpu_radius,Gpu_Generation_Producer producer) {
    prune_gpu_generation_claims(true);
    m_gpu_generation_cpu_radius=Visual_Render_Distance::clamp(cpu_radius);
    m_gpu_generation_producer=std::move(producer);
}

bool Chunk_Manager::gpu_generation_candidate(const glm::ivec3& position) const {
    if (!m_gpu_generation_producer || !m_world_generator || !m_vulkan_primary ||
        !m_promotion_tracking_safe || !m_promotion_storage_bound || m_stop_workers || capture_active() ||
        m_player_chunk.x==std::numeric_limits<int>::min() ||
        m_player_chunk.y==std::numeric_limits<int>::min()) return false;
    const Gpu_World_Streaming::Window window{m_player_chunk.x,m_player_chunk_y,m_player_chunk.y,
        m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};
    return Gpu_World_Streaming::candidate(window,position.x,position.y,position.z);
}

void Chunk_Manager::prune_gpu_generation_claims(bool all_pending) {
    bool changed=false;
    for (auto it=m_gpu_chunk_claims.begin();it!=m_gpu_chunk_claims.end();) {
        if (it->second.policy && !it->second.bound && (all_pending || !gpu_generation_candidate(it->first))) {
            it=m_gpu_chunk_claims.erase(it);changed=true;
        } else ++it;
    }
    if (changed) {m_column_backlog_generation=0;m_load_backlog=true;}
}

// Independent, bounded GPU-only admission. This intentionally runs every
// player update even when all CPU worker slots are full. Only the CPU loader
// restores saved chunks, and only the regular producer may claim unsaved ones.
void Chunk_Manager::pump_gpu_visual_streaming() {
    if(!m_vulkan_primary || !m_gpu_generation_producer || capture_active() ||
       m_gpu_visual_backlog.empty() || m_stop_workers) return;
    const auto now=std::chrono::steady_clock::now();
    if(now < m_next_gpu_visual_retry) return;
    const auto region=Region_File::get(m_world_file.get_region_path(m_generation_folder));
    if(!region) {
        m_next_gpu_visual_retry=now+std::chrono::milliseconds(100);
        return;
    }
    Gpu_World_Streaming::Budget gpu_budget;
    size_t scanned=0;
    // Bound both expensive filesystem/claim checks AND cheap skips. At high
    // visual radii the list can contain >10K entries; never scan all in a tick.
    constexpr size_t max_scanned=128;
    while(gpu_budget.available() && scanned<max_scanned &&
          m_gpu_visual_cursor<m_gpu_visual_backlog.size()) {
        const bool fair=GpuVisualScanPolicy::fairProbe(m_gpu_visual_probe_counter++);
        size_t& cursor=fair ? m_gpu_visual_fair_cursor : m_gpu_visual_cursor;
        if(fair && cursor>=m_gpu_visual_backlog.size()) cursor=0;
        const glm::ivec3 p=m_gpu_visual_backlog[cursor];
        ++scanned;
        if(!gpu_generation_candidate(p) || is_chunk_loaded(p.x,p.y,p.z) ||
           m_requested_chunks.contains(p.x,p.y,p.z) || cpu_generation_excluded(p)) {
            ++cursor;
            continue;
        }
        // Saved modifications must stay authoritative even in the far ring.
        if(m_chunk_io->has_saved(region,Region_File::Key{p.x,p.y,p.z})) {
            ++cursor;
            continue;
        }
        std::error_code ec;
        const bool legacy=std::filesystem::exists(m_world_file.get_legacy_chunk_path(
            p.x,p.y,p.z,m_generation_folder),ec);
        if(ec) {m_next_gpu_visual_retry=now+std::chrono::milliseconds(100);break;}
        if(legacy) {++cursor;continue;}
        const auto admitted=gpu_budget.admissions;
        const auto checked=gpu_budget.checks;
        offer_gpu_generation(p,gpu_budget);
        if(gpu_budget.admissions>admitted || cpu_generation_excluded(p)) {
            ++cursor;
            m_next_gpu_visual_retry={};
        } else if(gpu_budget.checks==checked) {
            // Rejected by a permanent guard, not by the bounded producer.
            ++cursor;
        } else {
            // CPU preparation queue or GPU memory temporarily full. Retry
            // this same position later, without spinning or shifting to CPU.
            m_next_gpu_visual_retry=now+std::chrono::milliseconds(12);
            break;
        }
    }
    if(m_gpu_visual_cursor==m_gpu_visual_backlog.size()) {
        // Revisit after evictions/cancellations without requiring movement.
        m_gpu_visual_cursor=0;
        m_next_gpu_visual_retry=now+std::chrono::milliseconds(250);
    }
}

void Chunk_Manager::offer_gpu_generation(const glm::ivec3& position,Gpu_World_Streaming::Budget& budget) {
    if (!budget.available() || m_gpu_chunk_claims.size()>=k_max_gpu_chunk_claims ||
        !gpu_generation_candidate(position)) return;
    ++budget.checks;
    const auto dimension=m_world_generator->get_dimension_id();
    const auto claim=claim_gpu_chunk(position,dimension);
    if (!claim) return;
    m_gpu_chunk_claims.at(position).policy=true;
    bool accepted=false;
    try {
        accepted=m_gpu_generation_producer({position,dimension,claim,m_generation_id});
    } catch (...) {
        // The callback only queues work; even a partially queued request
        // cannot publish after its unbound claim is revoked below.
    }
    if (accepted) { ++budget.admissions; return; }
    // Unlike an asynchronous cancellation, this job is STILL in the CPU
    // batch. No backlog reset is necessary. Never erase a bound claim.
    const auto it=m_gpu_chunk_claims.find(position);
    if (it!=m_gpu_chunk_claims.end() && it->second.serial==claim && !it->second.bound)
        m_gpu_chunk_claims.erase(it);
}

uint64_t Chunk_Manager::claim_gpu_chunk(const glm::ivec3& position, Dimension_Id dimension) {
    if (!m_world_generator || m_world_generator->get_dimension_id()!=dimension ||
        m_gpu_chunk_claims.size()>=k_max_gpu_chunk_claims || cpu_generation_excluded(position) ||
        !promotion_eligible(position)) return 0;
    const uint64_t claim=allocate_promotion_ticket();
    if (!claim) return 0;
    m_gpu_chunk_claims.emplace(position,Gpu_Chunk_Claim{claim,false});
    return claim;
}

bool Chunk_Manager::gpu_chunk_claim_current(const glm::ivec3& position,uint64_t claim) const {
    const auto it=m_gpu_chunk_claims.find(position);
    return claim && it!=m_gpu_chunk_claims.end() && it->second.serial==claim;
}

std::shared_ptr<Region_File> Chunk_Manager::gpu_chunk_persistence_region(
    const glm::ivec3& position,Dimension_Id dimension,uint64_t claim) const {
    if (!m_promotion_tracking_safe || !m_promotion_storage_bound || !m_world_generator ||
        m_world_generator->get_dimension_id()!=dimension ||
        !gpu_chunk_claim_current(position,claim) || !m_gpu_chunk_claims.at(position).bound ||
        promotion_reserved(position)) return {};
    return Region_File::get(m_world_file.get_region_path(m_generation_folder));
}

bool Chunk_Manager::bind_gpu_chunk_claim(const glm::ivec3& position,Dimension_Id dimension,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || !m_world_generator ||
        m_world_generator->get_dimension_id()!=dimension || m_gpu_chunk_claims.at(position).bound ||
        (m_gpu_chunk_claims.at(position).policy && !gpu_generation_candidate(position)) ||
        !promotion_eligible(position)) return false;
    m_gpu_chunk_claims.at(position).bound=true;
    return true;
}

bool Chunk_Manager::cancel_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || m_gpu_chunk_claims.at(position).bound) return false;
    m_gpu_chunk_claims.erase(position);
    // GPU-only cancellations are normal backpressure/eviction events, not a
    // CPU loading policy change. Rebuilding the entire rectangular CPU/GPU
    // worklist here can re-sort >100K sections for every failed GPU request.
    // Only hand work back to the CPU when it is currently in the CPU/guard zone.
    const auto zone=Gpu_World_Streaming::zone(gpu_world_window(),position.x,position.y,position.z);
    if(zone==Gpu_World_Streaming::Zone::Cpu || zone==Gpu_World_Streaming::Zone::Guard){
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
    return true;
}

bool Chunk_Manager::release_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || !m_gpu_chunk_claims.at(position).bound ||
        promotion_reserved(position)) return false;
    m_gpu_chunk_claims.erase(position);
    // A far-only resident release is handled by the bounded GPU worklist.
    // Only a newly CPU-owned coordinate needs a fresh CPU load plan.
    const auto zone=Gpu_World_Streaming::zone(gpu_world_window(),position.x,position.y,position.z);
    if(zone==Gpu_World_Streaming::Zone::Cpu || zone==Gpu_World_Streaming::Zone::Guard){
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
    return true;
}

uint64_t Chunk_Manager::reserve_gpu_chunk_promotion(const glm::ivec3& position, Dimension_Id dimension,
                                                    uint64_t claim) {
    if (!m_world_generator || m_world_generator->get_dimension_id()!=dimension ||
        promotion_reserved(position) ||
        (claim ? (!gpu_chunk_claim_current(position,claim) || !m_gpu_chunk_claims.at(position).bound)
               : m_gpu_chunk_claims.contains(position))) return 0;
    auto free=std::find_if(m_promotions.begin(),m_promotions.end(),[](const auto& p){return !p.ticket;});
    if (free==m_promotions.end() || !promotion_eligible(position)) return 0;
    const uint64_t ticket=allocate_promotion_ticket();
    if (!ticket) return 0;
    *free={ticket,position,claim};
    return ticket;
}

bool Chunk_Manager::cancel_gpu_chunk_promotion(uint64_t ticket) {
    if (!ticket) return false;
    for(auto& p:m_promotions) if (p.ticket==ticket) {
        p={};
        // The backlog may already have skipped this coordinate. Replan even
        // if the camera does not move, so CPU fallback can request it again.
        m_column_backlog_generation=0;
        m_load_backlog=true;
        return true;
    }
    return false;
}

void Chunk_Manager::cancel_all_gpu_promotions() {
    for(auto& p:m_promotions) if (p.ticket) cancel_gpu_chunk_promotion(p.ticket);
}

void Chunk_Manager::prepare_gpu_promotion_lighting(Chunk& chunk) {
    if(m_world_generator)init_chunk_sky_light(chunk,*m_world_generator,false);
}
bool Chunk_Manager::commit_gpu_chunk_promotion(uint64_t ticket,std::unique_ptr<Chunk> prepared,
                                               const std::function<bool()>& source_current) {
    if (!ticket || !prepared || !source_current) return false;
    auto reservation=std::find_if(m_promotions.begin(),m_promotions.end(),[&](const auto& p){return p.ticket==ticket;});
    if (reservation==m_promotions.end()) return false;
    const auto p=reservation->position;
    if ((reservation->claim && !gpu_chunk_claim_current(p,reservation->claim)) ||
        !promotion_eligible(p) || prepared->m_world_generator!=m_world_generator ||
        prepared->get_dimension_id()!=m_world_generator->get_dimension_id() ||
        prepared->get_chunk_x()!=p.x || prepared->get_chunk_y()!=p.y || prepared->get_chunk_z()!=p.z ||
        !prepared->is_modified() || prepared->get_mesh_version()!=0) return false;
    // Keep the normal fixed CPU slot pool and fresh instance IDs. Move the
    // private voxel storage, not the renderer identity or the old Chunk object.
    Chunk_Ptr pooled(m_chunk_pool->acquire(p.x,p.y,p.z,*m_world_generator),
                     Chunk_Slot_Release{m_chunk_pool.get()});
    if (!pooled) return false;
    pooled->m_blocks=std::move(prepared->m_blocks);
    pooled->m_block_light=std::move(prepared->m_block_light);
    pooled->m_layer_block_count=prepared->m_layer_block_count;
    pooled->m_column_top_opaque=prepared->m_column_top_opaque;
    pooled->mark_modified();
    pooled->mark_mesh_dirty();
    // Caller holds GPU-only authority and excludes concurrent producers. This
    // last gate is not itself a cross-thread ownership lock.
    if (!source_current()) return false;
    register_arrived_chunk({p,m_generation_id,std::move(pooled)});
    *reservation={};
    return true;
}

void Chunk_Manager::collect_finished_chunks() {
    OC_ZONE("ChunkMgr::collect_finished_chunks");
    // One small GPU submission OR one nonblocking completion per frame.
    pump_gpu_worldgen();

    // Insert completed chunks in short bursts. The old four-chunk cap throttled the
    // hand-off to meshing even when workers had already finished many chunks.
    // A time budget protects frame time; the soft cap guarantees steady queue progress.
    const float speed = glm::length(m_player_velocity);
    // Fast travel creates a much larger stream of completed columns. Increasing the main-
    // thread apply count with speed caused the worst possible feedback loop: at creative-flight
    // speed ~198 blocks/s the old formula tried to insert up to 18 chunks in one frame.
    // Throttle hand-off while moving quickly; worker queues continue in the background and the
    // priority system keeps the nearest chunks first.
    // Минимум, который применяется безусловно, раньше был 6 чанков: на загрузке мира это 6-12 мс на кадр
    // (вставка, 26 соседей, скан света, первая постановка меша) независимо от бюджета ниже. Теперь
    // безусловно идут 2-3 чанка, остальное — пока не вышел бюджет по времени; очередь готовых чанков
    // дорабатывается в следующие кадры.
    const size_t chunk_soft_cap = capture_active()
        ? capture_max_finished_chunks_per_frame
        : (speed >= 32.0f ? 2u : 3u);
    const size_t chunk_hard_cap = capture_active() ? capture_max_finished_chunks_per_frame : 8u;
    constexpr double chunk_apply_budget_ms = 1.25;
    const auto chunk_apply_start = std::chrono::steady_clock::now();
    size_t processed_chunks = 0;
    while (processed_chunks < chunk_hard_cap) {
        if (!capture_active() && processed_chunks >= chunk_soft_cap &&
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - chunk_apply_start).count() >= chunk_apply_budget_ms) break;
        Chunk_Result result;
        if (!m_completed_jobs.try_pop(result)) break;
        ++processed_chunks;

        // A late worker result must not publish into an exclusive GPU promotion.
        if (cpu_generation_excluded(result.position)) continue;
        m_requested_chunks.erase(result.position.x, result.position.y, result.position.z);

        if (!result.chunk || result.generation_id != m_generation_id ||
            is_chunk_loaded(result.position.x, result.position.y, result.position.z) ||
            !is_chunk_wanted(result.position)) {
            continue;
        }
        // CPU work already running when the ordinary slider shrank must not
        // resurrect unsaved procedural chunks in the GPU-only visual ring.
        if(m_vulkan_primary && m_gpu_generation_producer &&
           gpu_generation_candidate(result.position) && !result.chunk->is_modified()){
            const auto region=Region_File::get(m_world_file.get_region_path(m_generation_folder));
            const bool saved=region && m_chunk_io->has_saved(region,Region_File::Key{
                result.position.x,result.position.y,result.position.z});
            if(!saved){m_column_backlog_generation=0;m_load_backlog=true;continue;}
        }
        register_arrived_chunk(std::move(result));
    }

    // Новые чанки родились с пустой (нулевой) сеткой света — если рядом уже есть источники,
    // их свет должен "дотянуться" и в свежезагруженные соседние чанки. Пересчёт
    // инкрементальный (только добавляет свет, см. relight_block_light_new_chunks) и запускается только
    // когда реально что-то догрузилось.
    // Do not rebuild the entire skylight field after every generated chunk. Only the loaded
    // part of the affected X/Z column is recalculated; later chunk arrivals enqueue it again.
    // Захват области делает свет отдельной фазой (pump_capture_region): после загрузки ВСЕХ
    // чанков, один раз, а не на каждой волне.
    if (capture_active()) return;

    // Nether and End have no sky lighting. Block light still needs its own
    // incremental propagation and must not be disabled here.
    if (m_world_generator && !m_world_generator->get_dimension().has_sky_light) {
        m_columns_pending_sky_recompute.clear();
        m_pending_sky_edits.clear();
        relight_block_light_new_chunks(8);
        return;
    }

    // User edits use a local, deferred relight job. It is separate from the full-column
    // direct-sun pass used when a chunk streams in, so a block edit never forces every
    // vertical chunk in its 32x32 column to rebuild its mesh.
    if (!m_pending_sky_edits.empty()) process_pending_sky_edits(1);

    // Keep block-light propagation progressing even on frames where no new sky column was added.
    if (m_columns_pending_sky_recompute.empty()) {
        relight_block_light_new_chunks(8);
        return;
    }

    // Sky light is recalculated for the loaded part of each changed column before its final
    // remesh. The key is requeued whenever another chunk in the same X/Z column arrives.
    const bool have_player = m_player_chunk.x != std::numeric_limits<int>::min();
    struct Column { uint64_t key = 0; int64_t score = std::numeric_limits<int64_t>::max(); };
    constexpr size_t max_sky_columns_per_frame = 2;
    std::array<Column, max_sky_columns_per_frame> nearest_columns{};
    size_t nearest_count = 0;
    // Не создаём и не сортируем временный вектор на каждый кадр. Достаточно одним проходом
    // выбрать два ближайших ключа — больше двух колонок всё равно не обрабатывается за кадр.
    for (const uint64_t key : m_columns_pending_sky_recompute) {
        const int cx = static_cast<int>(static_cast<int32_t>(key >> 32));
        const int cz = static_cast<int>(static_cast<int32_t>(key & 0xFFFFFFFFu));
        int64_t score = 0;
        if (have_player) {
            const int64_t dx = static_cast<int64_t>(cx) - m_player_chunk.x;
            const int64_t dz = static_cast<int64_t>(cz) - m_player_chunk.y;
            score = dx * dx + dz * dz;
        }
        size_t insert_at = nearest_count;
        for (size_t i = 0; i < nearest_count; ++i) {
            if (score < nearest_columns[i].score ||
                (score == nearest_columns[i].score && key < nearest_columns[i].key)) {
                insert_at = i;
                break;
            }
        }
        if (insert_at >= max_sky_columns_per_frame) continue;
        const size_t new_count = std::min(max_sky_columns_per_frame, nearest_count + 1);
        for (size_t i = new_count - 1; i > insert_at; --i) nearest_columns[i] = nearest_columns[i - 1];
        nearest_columns[insert_at] = {key, score};
        nearest_count = new_count;
    }
    if (nearest_count == 0) return;

    // Recompute a small number of already-loaded columns even while neighboring vertical
    // chunks are still in flight. Missing chunks are treated as unknown/empty for now; when
    // any later chunk in the same column arrives, that column is queued again and the complete
    // loaded vertical slice is corrected. This prevents fresh ocean/surface chunks from
    // remaining at zero skylight forever during continuous streaming.
    const auto sky_start = std::chrono::steady_clock::now();
    constexpr double sky_budget_ms = 2.0;
    // Одна колонка пересчитывается целиком и стоит порядка 10 мс (в профиле загрузки мира: 9-18 мс), поэтому
    // бюджет выше проверялся только ПОСЛЕ неё и ничего не ограничивал. Теперь колонка не начинается, если
    // приём чанков в этом кадре уже занял sky_defer_after_ms: тогда кадр получается "лёгким", а свет догоняет
    // в следующем. Не больше sky_max_defer_frames кадров подряд, чтобы свет не отставал бесконечно.
    constexpr double sky_defer_after_ms = 2.0;
    constexpr int sky_max_defer_frames = 2;
    size_t processed_columns = 0;
    for (size_t i = 0; i < nearest_count; ++i) {
        if (processed_columns == 0 && m_sky_defer_frames < sky_max_defer_frames &&
            std::chrono::duration<double, std::milli>(sky_start - chunk_apply_start).count() >= sky_defer_after_ms) {
            ++m_sky_defer_frames;
            return;
        }
        const uint64_t key = nearest_columns[i].key;
        if (m_columns_pending_sky_recompute.erase(key) == 0) continue;
        const std::unordered_set<uint64_t> one_column{key};
        recompute_sky_lighting(one_column);
        ++processed_columns;
        if (std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - sky_start).count() >= sky_budget_ms) break;
    }
    m_frames_since_sky_recompute = 0;
    if (processed_columns > 0) {
        m_sky_defer_frames = 0;
        relight_block_light_new_chunks(8);
    }

}

void Chunk_Manager::collect_finished_mesh_jobs() {
    OC_ZONE("ChunkMgr::collect_finished_mesh_jobs");

    const size_t mesh_cap = capture_active() ? capture_max_finished_meshes_per_frame : 32;
    size_t processed_meshes = 0;
    // Applying a completed mesh only moves its packed GPU payload and section metadata.
    // Drain bursts instead of leaving finished work queued behind a four-result limit.
    constexpr double apply_budget_ms = 1.5;
    const auto apply_start = std::chrono::steady_clock::now();
    const size_t mesh_hard_cap = capture_active() ? mesh_cap : 192;
    while (true) {
        Mesh_Result result;
        // Срочные результаты (правка блока) применяются сразу, без лимита кадра.
        const bool is_urgent = m_completed_urgent_mesh_jobs.try_pop(result);
        if (!is_urgent) {
            if (processed_meshes >= mesh_hard_cap) break;
            if (processed_meshes >= mesh_cap &&
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - apply_start).count()
                    >= apply_budget_ms) break;
            std::unique_ptr<Mesh_Result> prioritized_result;
            if (!m_completed_mesh_jobs.try_pop(prioritized_result)) break;
            if (!prioritized_result) continue;
            result = std::move(*prioritized_result);
            ++processed_meshes;
        }

        // Мир пересоздан (F6/новый seed) уже после того, как эта задача была поставлена —
        // результат относится к чанкам, которых больше нет. Тихо отбрасываем. Состояние позиции
        // (pending/requeue) при этом не трогаем: оно уже может принадлежать новой задаче.
        if (result.generation_id != m_generation_id) {
            continue;
        }

        // Чанк успели выгрузить (игрок ушёл далеко), пока задача летала в воркере — применять
        // результат некуда. Хуже того: на той же позиции мог уже появиться ДРУГОЙ объект (выгрузили
        // и загрузили заново). Тогда результат устарел, а pending/requeue позиции относятся к новой
        // задаче. Поэтому сверяем объект и только при совпадении трогаем состояние позиции.
        Chunk* chunk = get_chunk(result.position.x, result.position.y, result.position.z);
        if (!chunk || chunk->get_instance_id() != result.instance_id) {
            continue;
        }

        // Позже поставлена более новая задача (срочная правка): этот результат устарел. Состояние позиции
        // принадлежит новой задаче и остаётся как есть.
        if (result.seq < chunk->get_mesh_seq_issued()) {
            continue;
        }

        m_pending_mesh_rebuilds.erase(result.position.x, result.position.y, result.position.z);
        const bool should_requeue =
            m_mesh_rebuild_requeue.erase(result.position.x, result.position.y, result.position.z);

        // Пометка грязности пришла после снимка этой задачи (например, свет соседа пересчитали уже
        // после постановки): снимок её не учитывает. apply_mesh снимает флаг, поэтому без сравнения
        // счётчика такая правка терялась бы, и меш оставался устаревшим.
        const bool dirtied_after_snapshot = chunk->get_dirty_epoch() != result.dirty_epoch;
        // Флаг геометрии до применения: применение его сбрасывает, а повторная пометка должна остаться
        // световой, если после снимка менялся только свет.
        const bool geometry_dirty_before_apply = chunk->is_geometry_dirty();
        result.meshes.urgent_update = result.urgent;
        chunk->apply_mesh(std::move(result.meshes));

        // Если данные изменились во время обычного мешинга, не запускаем ещё один
        // проход немедленно: оставляем чанк dirty, чтобы rebuild_dirty_chunks дождался
        // соседей/света и объединил несколько изменений в одну финальную пересборку.
        // Срочные пользовательские правки сохраняют немедленный приоритет.
        if (should_requeue || dirtied_after_snapshot) {
            if (result.urgent) {
                enqueue_mesh_rebuild(result.position.x, result.position.y, result.position.z, true);
            } else if (dirtied_after_snapshot && !geometry_dirty_before_apply) {
                chunk->mark_light_dirty();
            } else {
                chunk->mark_mesh_dirty();
            }
        }
    }
}

void Chunk_Manager::rebuild_dirty_chunks() {
    OC_ZONE("ChunkMgr::rebuild_dirty_chunks");
    if (m_vulkan_primary && !capture_active()) return;
    const float speed = glm::length(m_player_velocity);
    const size_t enqueue_cap = capture_active()
        ? capture_max_mesh_jobs_enqueued_per_frame
        : std::min<size_t>(max_mesh_jobs_enqueued_per_frame,
                           std::max<size_t>(8, static_cast<size_t>(8.0f + speed / 32.0f)));

    // Раньше обход шёл в порядке хеш-таблицы: порядок мешинга выходил случайным, лимит тратился на
    // чанки, у которых задача уже летела, а каждый такой вызов ещё и взводил requeue (лишняя
    // пересборка). Теперь собираем только реальных кандидатов (грязные, без летящей задачи, с
    // готовым окружением) и отдаём в работу ближайших к игроку; в лимит идут только настоящие постановки.
    const bool have_player = m_player_chunk.x != std::numeric_limits<int>::min();
    const bool stream_idle = m_requested_chunks.empty() && !m_load_backlog;
    const int min_cy = Config::world_min_chunk_y;
    const int max_cy = Config::world_max_chunk_y;
    const auto neighbors_settled = [&](const glm::ivec3& p) {
        if (capture_active() || stream_idle) return true;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if ((dx | dy | dz) == 0) continue;
                    const glm::ivec3 n = p + glm::ivec3(dx, dy, dz);
                    if (n.y < min_cy || n.y > max_cy) continue;
                    if (is_chunk_loaded(n.x, n.y, n.z)) continue;
                    if (m_requested_chunks.contains(n.x, n.y, n.z)) return false;
                    // Не загружен и не запрошен: либо вне окна (не будет никогда), либо ещё не запрошен.
                    if (is_chunk_wanted(n)) return false;
                }
            }
        }
        return true;
    };

    // Initial meshes are queued directly from collect_finished_chunks(). Keep the scan
    // focused on follow-up remeshes and do not serialize first-time meshes by load ring.

    // Нет грязных чанков, и с прошлого скана никто грязным не стал — сканировать нечего.
    if (m_dirty_scan_clean && m_dirty_scan_events == Chunk::dirty_event_count() &&
        m_dirty_scan_set_epoch == m_chunk_set_epoch) {
        return;
    }
    const uint64_t scan_events = Chunk::dirty_event_count();
    const uint64_t scan_set_epoch = m_chunk_set_epoch;
    size_t dirty_seen = 0;

    struct Candidate { glm::ivec3 pos; int score; };
    const auto candidate_less = [](const Candidate& a, const Candidate& b) { return a.score < b.score; };
    // Only enqueue_cap entries can be submitted. Keep the closest ones in a bounded
    // max-heap instead of allocating and partially sorting every eligible dirty chunk.
    std::vector<Candidate> candidates;
    candidates.reserve(enqueue_cap);
    m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
        if (!chunk->is_mesh_dirty()) return;
        if (m_pending_mesh_rebuilds.contains(key.x, key.y, key.z)) return;
        ++dirty_seen;
        const bool first_mesh = chunk->get_mesh_version() == 0;
        if (!first_mesh && !capture_active() && !m_columns_pending_sky_recompute.empty() &&
            m_columns_pending_sky_recompute.count(
                (static_cast<uint64_t>(static_cast<uint32_t>(key.x)) << 32) |
                static_cast<uint32_t>(key.z))) return;   // для повторной сборки ждём готовый свет
        if (!first_mesh && !neighbors_settled(key)) return;
        int score = 0;
        if (have_player) {
            const int dx = key.x - m_player_chunk.x;
            const int dz = key.z - m_player_chunk.y;
            const int dy = key.y - m_player_chunk_y;
            score = dx * dx + dz * dz + dy * dy * 4;
        }
        const Candidate candidate{key, score};
        if (candidates.size() < enqueue_cap) {
            candidates.push_back(candidate);
            std::push_heap(candidates.begin(), candidates.end(), candidate_less);
        } else if (candidate_less(candidate, candidates.front())) {
            std::pop_heap(candidates.begin(), candidates.end(), candidate_less);
            candidates.back() = candidate;
            std::push_heap(candidates.begin(), candidates.end(), candidate_less);
        }
    });
    m_dirty_scan_clean = dirty_seen == 0;
    m_dirty_scan_events = scan_events;
    m_dirty_scan_set_epoch = scan_set_epoch;
    if (candidates.empty()) return;

    std::sort_heap(candidates.begin(), candidates.end(), candidate_less);
    // Постановка одной задачи копирует снимок чанка и кольцо соседей (в профиле загрузки — до ~1.5 мс),
    // а 8-16 задач за кадр давали 12-24 мс на главном потоке. Ограничиваем время; не поставленные чанки
    // остаются грязными и уйдут в работу в следующих кадрах (ближайшие к игроку — первыми).
    constexpr double enqueue_budget_ms = 2.5;
    constexpr size_t enqueue_min_jobs = 2;
    const auto enqueue_start = std::chrono::steady_clock::now();
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (!capture_active() && i >= enqueue_min_jobs &&
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - enqueue_start).count() >= enqueue_budget_ms) break;
        enqueue_mesh_rebuild(candidates[i].pos.x, candidates[i].pos.y, candidates[i].pos.z);
    }
}

void Chunk_Manager::prepare_for_reload() {
    cancel_all_gpu_promotions();
    // Prevent old workers from publishing results while clear() is releasing
    // their chunk slots. Do not restart this manager; Game replaces it.
    stop_workers();
}

void Chunk_Manager::clear() {
    cancel_all_gpu_promotions();
    m_promotion_tracking_safe=false;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        ++m_generation_id;
    }
    clear_gpu_worldgen();
    m_chunks.for_each([this](const glm::ivec3& position, const Chunk_Ptr& chunk) {
        if (!save_chunk_to_disk(*chunk)) {
            LOG_ERROR("Chunk_Manager::clear: не удалось сохранить чанк " +
                      std::to_string(position.x) + " " + std::to_string(position.y) + " " +
                      std::to_string(position.z));
        }
        m_unloaded_since_last_query.push_back(position);
    });
    // Сначала обязательно дожидаемся асинхронного писателя: write_batch обновляет индекс
    // региона только после записи payload. Если сбросить индекс раньше, сохранённые выше
    // чанки могут остаться без актуальной записи в заголовке region-файла.
    m_chunk_io->drain();
    m_world_file.flush_chunks(m_generation_folder);
    m_chunks.clear();
    ++m_chunk_set_epoch;
    m_requested_chunks.clear();
    m_column_load_backlog.clear();
    m_column_load_backlog_cursor = 0;
    m_gpu_visual_backlog.clear();
    m_gpu_visual_cursor=0;
    m_gpu_visual_fair_cursor=0;
    m_gpu_visual_probe_counter=0;
    m_gpu_visual_center={std::numeric_limits<int>::min(),std::numeric_limits<int>::min()};
    m_gpu_visual_center_y=std::numeric_limits<int>::min();
    m_gpu_visual_radius=-1;
    m_gpu_visual_cpu_radius=-1;
    m_gpu_visual_vertical_half=-1;
    m_gpu_visual_generation=0;
    m_column_backlog_center = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
    m_column_backlog_radius = -1;
    m_column_backlog_vertical_half = -1;
    m_column_backlog_generation = 0;
    m_load_backlog = false;
    m_gpu_cpu_handoff_dirty=false;
    m_pending_mesh_rebuilds.clear();
    m_mesh_rebuild_requeue.clear();
    m_light_sources.clear();
    m_chunks_pending_block_light.clear();
    m_fluids.clear();
    m_processing_fluid_ticks = false;
    m_fluid_save_pending.clear();
    m_fluid_save_queue.clear();
    m_fluid_light_regions.clear();
    m_fluid_light_queue.clear();
    m_columns_pending_sky_recompute.clear();
    m_pending_sky_edits.clear();
    m_sunlight_heightmap.clear();
    m_frames_since_sky_recompute = 0;
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
    m_player_chunk_y = 0;

    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        m_pending_jobs.clear();
        m_pending_region_prep_jobs.clear();
        m_pending_job_count.store(0);
        m_pending_mesh_jobs.clear();
        m_pending_mesh_count.store(0);
        m_region_waiting_columns.clear();
        m_regions_preparing.clear();
        m_region_prep_queued_mask.clear();
    }
    m_completed_jobs.clear();
    m_completed_mesh_jobs.clear();
    m_completed_urgent_mesh_jobs.clear();
    m_urgent_mesh_set.clear();
    m_urgent_mesh_list.clear();
}

Chunk* Chunk_Manager::get_chunk(int cx, int cy, int cz) {
    return m_chunks.find(cx, cy, cz);
}

const Chunk* Chunk_Manager::get_chunk(int cx, int cy, int cz) const {
    return m_chunks.find(cx, cy, cz);
}

Block_Types Chunk_Manager::get_block_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) {
        return Block_Types::Air;
    }

    const int cx = Math_Helpers::floor_div(wx, Config::chunk_size);
    const int cy = Math_Helpers::floor_div(wy, Config::chunk_height);
    const int cz = Math_Helpers::floor_div(wz, Config::chunk_size);
    const int lx = wx - cx * Config::chunk_size;
    const int ly = wy - cy * Config::chunk_height;
    const int lz = wz - cz * Config::chunk_size;

    // Запросы коллизий идут сериями по соседним клеткам одного чанка: помним последний найденный чанк
    // (на поток). Ключ — менеджер + эпоха набора чанков (растёт при любой вставке/выгрузке/очистке), так что
    // устаревший указатель не используется. Промах (чанка нет) не кэшируется.
    struct Last_Lookup { uint64_t owner = 0; uint64_t epoch = 0; int cx = 0, cy = 0, cz = 0; const Chunk* chunk = nullptr; };
    thread_local Last_Lookup last;
    const Chunk* chunk;
    if (last.chunk && last.owner == m_chunk_lookup_identity && last.epoch == m_chunk_set_epoch &&
        last.cx == cx && last.cy == cy && last.cz == cz) {
        chunk = last.chunk;
    } else {
        chunk = get_chunk(cx, cy, cz);
        if (chunk) last = {m_chunk_lookup_identity, m_chunk_set_epoch, cx, cy, cz, chunk};
    }
    if (chunk) {
        return chunk->get_block(lx, ly, lz);
    }

    if (m_world_generator) {
        return m_world_generator->get_block(wx, wy, wz);
    }

    return Block_Types::Air;
}

uint8_t Chunk_Manager::get_block_meta_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) return 0;
    const int cx = Math_Helpers::floor_div(wx, Config::chunk_size);
    const int cy = Math_Helpers::floor_div(wy, Config::chunk_height);
    const int cz = Math_Helpers::floor_div(wz, Config::chunk_size);
    const Chunk* chunk = get_chunk(cx, cy, cz);
    if (!chunk) return 0;
    return chunk->get_meta(wx - cx * Config::chunk_size, wy - cy * Config::chunk_height,
                           wz - cz * Config::chunk_size);
}

// Меняет только метаданные блока (например, состояние горящей печи). Chunk::set_meta
// также помечает чанк изменённым, поэтому эти изменения проходят тем же путём сохранения.
bool Chunk_Manager::set_block_meta_world(int wx, int wy, int wz, uint8_t meta) {
    if (wy < Config::world_min_y || wy > Config::world_max_y) return false;
    const int cx = Math_Helpers::floor_div(wx, Config::chunk_size);
    const int cy = Math_Helpers::floor_div(wy, Config::chunk_height);
    const int cz = Math_Helpers::floor_div(wz, Config::chunk_size);
    Chunk* chunk = get_chunk(cx, cy, cz);
    if (!chunk) return false;
    const int lx = wx - cx * Config::chunk_size;
    const int ly = wy - cy * Config::chunk_height;
    const int lz = wz - cz * Config::chunk_size;
    if (chunk->get_meta(lx, ly, lz) == meta) return false;
    chunk->set_meta(lx, ly, lz, meta);
    // Метаданные блока (направление, состояние печи и т.п.) сохраняются тем же путём,
    // что и id блока. Запись асинхронная, поэтому кадр не ждёт завершения дискового IO.
    if (!save_chunk_to_disk(*chunk)) {
        LOG_ERROR("Chunk_Manager: не удалось поставить метаданные чанка на сохранение");
    }
    // Метаданные влияют только на грани самого блока (соседние чанки не пересобираем).
    request_urgent_mesh_rebuild(cx, cy, cz);
    if(m_block_change_listener)m_block_change_listener({wx,wy,wz});
    return true;
}

// Центральная точка изменения блока в мировых координатах. Помимо самих данных здесь
// синхронизируются block entities, свет, меши соседей и флаг сохранения чанка.
bool Chunk_Manager::set_block_world(int wx, int wy, int wz, Block_Types type, uint8_t meta) {
    if (wy < Config::world_min_y || wy > Config::world_max_y) {
        return false;
    }

    const int cx = Math_Helpers::floor_div(wx, Config::chunk_size);
    const int cy = Math_Helpers::floor_div(wy, Config::chunk_height);
    const int cz = Math_Helpers::floor_div(wz, Config::chunk_size);
    const int lx = wx - cx * Config::chunk_size;
    const int ly = wy - cy * Config::chunk_height;
    const int lz = wz - cz * Config::chunk_size;

    Chunk* chunk = get_chunk(cx, cy, cz);
    if (!chunk) {
        return false;
    }

    const Block_Types old_type = chunk->get_block(lx, ly, lz);
    const Block_Registry& registry = Block_Registry::get_instance();
    const bool* sky_transparent = registry.sky_transparent_table();
    const bool sky_opacity_changed = sky_transparent[static_cast<Block_ID>(old_type)] !=
                                     sky_transparent[static_cast<Block_ID>(type)];
    // Зафиксировать старый top ДО изменения блока: от него зависит диапазон, который
    // придётся перелить после правки. Кэш остаётся прежним до обработки отложенной задачи.
    if (sky_opacity_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
        (void)sunlight_height_at(wx, wz);
    const bool geometry_changed = chunk->set_block(lx, ly, lz, type);
    // Метаданные применяются ВСЕГДА, в том числе нулевые. Chunk::set_block у того же самого блока выходит
    // сразу и метаданные не трогает, а при смене блока они уже сброшены. Раньше нулевые пропускались
    // (if (meta != 0)), и "течение уровня 1 -> источник" (вода с двумя соседними источниками, правило
    // бесконечного источника) не применялось: клетка оставалась течением, симуляция каждые 5 тиков заново
    // решала сделать её источником, и так бесконечно. На каждом береговом чанке это были сотни правок в
    // секунду, и каждая правка копировала чанк на запись на диск, помечала его изменённым, будила соседние
    // жидкие клетки и срочно пересобирала меш чанка (на границе — и соседей).
    const bool meta_changed = chunk->get_meta(lx, ly, lz) != meta;
    if (meta_changed) chunk->set_meta(lx, ly, lz, meta);
    sync_block_entity(wx, wy, wz, old_type, type);
    if (geometry_changed || meta_changed || meta != 0) request_urgent_mesh_rebuild(cx, cy, cz);

    // Правленая клетка видна мешам тех соседей, в чьей 3x3x3 окрестности она лежит: для граней —
    // шесть соседей, для AO — ещё рёбра и углы. Пересобираем каждого загруженного из них.
    if (old_type != type || meta_changed) for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if ((dx | dy | dz) == 0) continue;
                if ((dx < 0 && lx != 0) || (dx > 0 && lx != Config::chunk_size - 1)) continue;
                if ((dy < 0 && ly != 0) || (dy > 0 && ly != Config::chunk_height - 1)) continue;
                if ((dz < 0 && lz != 0) || (dz > 0 && lz != Config::chunk_size - 1)) continue;
                if (get_chunk(cx + dx, cy + dy, cz + dz)) {
                    request_urgent_mesh_rebuild(cx + dx, cy + dy, cz + dz);
                }
            }
        }
    }

    // Источники света (блоки с light_emission > 0: Sun Stone, факел, лава) хранятся по чанкам
    // (см. m_light_sources). Правка пересчитывает свет только в кубе вокруг себя: свет блока не
    // уходит дальше Config::max_light_level клеток (см. relight_block_light_near).
    const bool old_emits_light = get_block_props(old_type).light_emission > 0;
    const bool new_emits_light = get_block_props(type).light_emission > 0;
    const glm::ivec3 world_pos{wx, wy, wz};

    if (old_type != type) {
        if (old_emits_light) remove_light_source(world_pos);
        if (new_emits_light) add_light_source(world_pos);
    }

    // Changing ONLY lava flow metadata must not delete/reinsert an emitter or
    // relight a 29x29x29 region. Light propagation changes only if emission or
    // light transparency actually changes, regardless of whether the block emits.
    const bool* transparency = registry.transparent_table();
    const bool same_transparency =
        transparency[static_cast<Block_ID>(old_type)] == transparency[static_cast<Block_ID>(type)];
    const uint8_t old_emission = get_block_props(old_type).light_emission;
    const uint8_t new_emission = get_block_props(type).light_emission;
    const bool light_unaffected = same_transparency && old_emission == new_emission;
    if (!light_unaffected) {
        if (m_processing_fluid_ticks) {
            constexpr int tile = 4;
            const glm::ivec3 region{
                floor_div_chunk(wx, tile), floor_div_chunk(wy, tile), floor_div_chunk(wz, tile)};
            // If transparency is unchanged, only the emitter's own light radius
            // can change (lava = 5). Otherwise other nearby light may reroute.
            const int radius = same_transparency
                ? std::max<int>(old_emission, new_emission) : Config::max_light_level;
            const auto [it, inserted] = m_fluid_light_regions.try_emplace(
                region, static_cast<uint8_t>(radius));
            if (inserted) m_fluid_light_queue.push_back(region);
            else it->second = std::max<uint8_t>(it->second, static_cast<uint8_t>(radius));
        } else {
            relight_block_light_near(world_pos);
        }
    }

    // Прямой солнечный свет пересчитывается от карты высот, а не синхронно в обработчике
    // правки. Колонка попадёт в frame-budget очередь; меши этой колонки не отправятся на
    // перестройку, пока новая карта света не будет применена.
    if (sky_opacity_changed) queue_sunlight_edit(wx, wy, wz);

    // Отмечаем чанк изменённым и сразу ставим актуальный снимок в асинхронную очередь.
    // Главный поток копирует данные в stage, но сам файл пишет отдельный writer-поток.
    // Chunk_IO объединяет ещё не начатые записи одного ключа, чтобы серия быстрых правок
    // не создавала очередь из устаревших копий одного и того же чанка.
    chunk->mark_modified();
    if (m_processing_fluid_ticks) {
        if (!m_fluid_save_pending.contains(cx, cy, cz)) {
            m_fluid_save_pending.insert(cx, cy, cz);
            m_fluid_save_queue.push_back({cx, cy, cz});
        }
    } else if (!save_chunk_to_disk(*chunk)) {
        LOG_ERROR("Chunk_Manager: не удалось поставить изменённый чанк на сохранение");
    }

    // Соседние жидкости должны отреагировать на правку (вода хлынет в пробитую стену).
    m_fluids.notify_changed(*this, world_pos);
    if(m_block_change_listener&&(old_type!=type||meta_changed))m_block_change_listener(world_pos);

    return true;
}

void Chunk_Manager::set_blocks_world_batch(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                           std::vector<glm::ivec3>& out_changed, const std::vector<uint8_t>* metadata) {
    if (metadata && metadata->size()!=writes.size()) return;
    const Block_Registry& registry = Block_Registry::get_instance();
    const bool* transparency = registry.transparent_table();
    const bool* sky_transparent = registry.sky_transparent_table();
    std::unordered_map<uint64_t, Pending_Sky_Edit> sky_edits_to_rebuild;
    glm::ivec3 light_lo(std::numeric_limits<int>::max());
    glm::ivec3 light_hi(std::numeric_limits<int>::min());
    bool any_light_change = false;
    // Несколько клеток одной массовой операции часто лежат в одном чанке.
    // Сохраним каждый затронутый чанк один раз после завершения пакетного изменения.
    std::unordered_set<Chunk*> chunks_to_save;
    std::unordered_set<glm::ivec3,Chunk_Key_Hash> dirty_meshes;

    for (size_t i=0;i<writes.size();++i) {
        const auto& [pos,type]=writes[i];
        if (pos.y < Config::world_min_y || pos.y > Config::world_max_y) continue;
        const int cx = Math_Helpers::floor_div(pos.x, Config::chunk_size);
        const int cy = Math_Helpers::floor_div(pos.y, Config::chunk_height);
        const int cz = Math_Helpers::floor_div(pos.z, Config::chunk_size);
        const int lx = pos.x - cx * Config::chunk_size;
        const int ly = pos.y - cy * Config::chunk_height;
        const int lz = pos.z - cz * Config::chunk_size;

        Chunk* chunk = get_chunk(cx, cy, cz);
        if (!chunk) continue;

        const Block_Types old_type = chunk->get_block(lx, ly, lz);
        const bool sky_opacity_changed = sky_transparent[static_cast<Block_ID>(old_type)] !=
                                         sky_transparent[static_cast<Block_ID>(type)];
        if (sky_opacity_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light)) {
            // Сохраняем старую высоту до первого блока пакетной операции в этой X/Z-колонке.
            (void)sunlight_height_at(pos.x, pos.z);
            const uint64_t key = sunlight_world_column_key(pos.x, pos.z);
            auto [it, inserted] = sky_edits_to_rebuild.try_emplace(
                key, Pending_Sky_Edit{pos.x, pos.z, pos.y, pos.y});
            if (!inserted) {
                it->second.min_y = std::min(it->second.min_y, pos.y);
                it->second.max_y = std::max(it->second.max_y, pos.y);
            }
        }
        const bool geometry_changed = chunk->set_block(lx, ly, lz, type);
        const bool meta_changed=metadata && chunk->get_meta(lx,ly,lz)!=(*metadata)[i];
        if(meta_changed)chunk->set_meta(lx,ly,lz,(*metadata)[i]);
        sync_block_entity(pos.x, pos.y, pos.z, old_type, type);
        chunk->mark_modified();
        chunks_to_save.insert(chunk);

        // A fully enclosed opaque-cube replacement is invisible and does not dirty the
        // section. All other edits rebuild only their marked section mask.
        if (geometry_changed || meta_changed) dirty_meshes.insert({cx,cy,cz});
        if (lx == 0 || lx == Config::chunk_size - 1 || ly == 0 || ly == Config::chunk_height - 1 ||
            lz == 0 || lz == Config::chunk_size - 1) {
            for (int dz = -1; dz <= 1; ++dz)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if ((dx | dy | dz) == 0) continue;
                        if ((dx < 0 && lx != 0) || (dx > 0 && lx != Config::chunk_size - 1)) continue;
                        if ((dy < 0 && ly != 0) || (dy > 0 && ly != Config::chunk_height - 1)) continue;
                        if ((dz < 0 && lz != 0) || (dz > 0 && lz != Config::chunk_size - 1)) continue;
                        dirty_meshes.insert({cx + dx, cy + dy, cz + dz});
                    }
        }

        // Источники света: учитываются по клетке, как в set_block_world.
        const bool old_emits = get_block_props(old_type).light_emission > 0;
        const bool new_emits = get_block_props(type).light_emission > 0;
        if (old_type != type) {
            if (old_emits) remove_light_source(pos);
            if (new_emits) add_light_source(pos);
        }

        const bool light_unaffected =
            transparency[static_cast<Block_ID>(old_type)] == transparency[static_cast<Block_ID>(type)] &&
            get_block_props(old_type).light_emission == get_block_props(type).light_emission;
        if (!light_unaffected) {
            any_light_change = true;
            light_lo = glm::min(light_lo, pos);
            light_hi = glm::max(light_hi, pos);
        }

        m_fluids.notify_changed(*this, pos);
        out_changed.push_back(pos);
        if(m_block_change_listener&&(old_type!=type||meta_changed))m_block_change_listener(pos);
    }

    for(const auto& p:dirty_meshes) request_urgent_mesh_rebuild(p.x,p.y,p.z);

    // Один пересчёт света на коробку всех изменений с запасом max_light_level (как для одной правки).
    if (any_light_change) {
        constexpr int r = Config::max_light_level;
        relight_block_light_box(light_lo.x - r, std::max(Config::world_min_y, light_lo.y - r), light_lo.z - r,
                                light_hi.x + r, std::min(Config::world_max_y, light_hi.y + r), light_hi.z + r);
    }
    for (const auto& [key, edit] : sky_edits_to_rebuild) {
        (void)key;
        queue_sunlight_edit(edit.world_x, edit.min_y, edit.world_z);
        if (edit.max_y != edit.min_y) {
            queue_sunlight_edit(edit.world_x, edit.max_y, edit.world_z);
        }
    }

    // После пакетной операции в очередь попадает только последний снимок каждого чанка.
    for (Chunk* chunk : chunks_to_save) {
        if (chunk && !save_chunk_to_disk(*chunk)) {
            LOG_ERROR("Chunk_Manager: не удалось поставить чанк из пакетного изменения на сохранение");
        }
    }
}

glm::ivec3 Chunk_Manager::get_chunk_coords_for_world(int wx, int wy, int wz) const {
    return {
        Math_Helpers::floor_div(wx, Config::chunk_size),
        Math_Helpers::floor_div(wy, Config::chunk_height),
        Math_Helpers::floor_div(wz, Config::chunk_size)
    };
}

uint8_t Chunk_Manager::get_light_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) {
        return 0;
    }
    const glm::ivec3 c = get_chunk_coords_for_world(wx, wy, wz);
    const Chunk* chunk = get_chunk(c.x, c.y, c.z);
    if (!chunk) {
        return 0;
    }
    const int lx = wx - c.x * Config::chunk_size;
    const int ly = wy - c.y * Config::chunk_height;
    const int lz = wz - c.z * Config::chunk_size;
    return chunk->get_light(lx, ly, lz);
}

uint8_t Chunk_Manager::get_packed_light_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) return 0;
    const glm::ivec3 c = get_chunk_coords_for_world(wx, wy, wz);
    const Chunk* chunk = get_chunk(c.x, c.y, c.z);
    if (!chunk) return 0;
    const int lx = wx - c.x * Config::chunk_size;
    const int ly = wy - c.y * Config::chunk_height;
    const int lz = wz - c.z * Config::chunk_size;
    return chunk->get_packed_light(lx, ly, lz);
}

bool Chunk_Manager::set_light_world(int wx, int wy, int wz, uint8_t level) {
    if (wy < Config::world_min_y || wy > Config::world_max_y) {
        return false;
    }
    const glm::ivec3 c = get_chunk_coords_for_world(wx, wy, wz);
    Chunk* chunk = get_chunk(c.x, c.y, c.z);
    if (!chunk) {
        return false;
    }
    const int lx = wx - c.x * Config::chunk_size;
    const int ly = wy - c.y * Config::chunk_height;
    const int lz = wz - c.z * Config::chunk_size;
    chunk->set_light(lx, ly, lz, level);
    return true;
}

void Chunk_Manager::refresh_sunlight_height_column(int chunk_x, int chunk_z) {
    const uint64_t key = sunlight_column_key(chunk_x, chunk_z);
    auto [column_it, inserted] = m_sunlight_heightmap.try_emplace(key);
    Sunlight_Height_Column& column = column_it->second;
    const bool has_sky = m_world_generator && m_world_generator->get_dimension().has_sky_light;
    const bool has_ground = has_sky && m_world_generator->get_dimension().ground;
    const int empty_height = Config::world_min_y - 1;

    // Сначала разрешаем вертикальный стек один раз. Локальные heightmap чанков уже построены
    // при генерации/чтении с диска, поэтому в цикле по 1024 столбцам нет чтения самих блоков.
    std::array<Chunk*, Config::world_height_chunks> vertical_chunks{};
    struct Loaded_Height_Chunk { Chunk* chunk; int base_y; };
    std::array<Loaded_Height_Chunk, Config::world_height_chunks> loaded_chunks{};
    size_t loaded_count = 0;
    for (int cy = Config::world_min_chunk_y; cy <= Config::world_max_chunk_y; ++cy) {
        Chunk* chunk = get_chunk(chunk_x, cy, chunk_z);
        vertical_chunks[static_cast<size_t>(cy - Config::world_min_chunk_y)] = chunk;
        if (chunk) loaded_chunks[loaded_count++] = {chunk, cy * Config::chunk_height};
    }

    if (has_ground && !column.generated_valid) {
        for (int z = 0; z < Config::chunk_size; ++z) {
            for (int x = 0; x < Config::chunk_size; ++x) {
                const int wx = chunk_x * Config::chunk_size + x;
                const int wz = chunk_z * Config::chunk_size + z;
                column.generated[static_cast<size_t>(z) * Config::chunk_size + x] = static_cast<int16_t>(
                    std::clamp(m_world_generator->get_height(wx, wz), empty_height, Config::world_max_y));
            }
        }
        column.generated_valid = true;
    }

    for (int z = 0; z < Config::chunk_size; ++z) {
        for (int x = 0; x < Config::chunk_size; ++x) {
            int generated_top = empty_height;
            int generated_surface_cy = std::numeric_limits<int>::min();
            if (has_ground) {
                generated_top = column.generated[static_cast<size_t>(z) * Config::chunk_size + x];
                generated_surface_cy = floor_div_chunk(generated_top, Config::chunk_height);
            }
            // Когда чанк, содержащий сгенерированную поверхность, загружен, его карта
            // становится авторитетной. Это важно после добычи верхнего блока: нельзя
            // оставлять прежнюю высоту генератора как вечный «пол» heightmap.
            const bool surface_chunk_loaded = generated_surface_cy >= Config::world_min_chunk_y &&
                generated_surface_cy <= Config::world_max_chunk_y &&
                vertical_chunks[static_cast<size_t>(generated_surface_cy - Config::world_min_chunk_y)] != nullptr;
            const size_t column_index = static_cast<size_t>(z) * Config::chunk_size + x;
            // Пока чанк с исходной поверхностью выгружен, сохраняем последний известный
            // (возможно изменённый игроком) уровень. Иначе временная выгрузка верхнего
            // чанка вернула бы в heightmap исходную высоту генератора и дала бы вспышку света.
            int top = surface_chunk_loaded ? empty_height
                     : (inserted ? generated_top : static_cast<int>(column.top[column_index]));
            for (size_t i = 0; i < loaded_count; ++i) {
                const auto& loaded = loaded_chunks[i];
                const int local_top = loaded.chunk->get_column_top_opaque(x, z);
                if (local_top >= 0) top = std::max(top, loaded.base_y + local_top);
            }
            column.top[column_index] = static_cast<int16_t>(top);
        }
    }
}

int Chunk_Manager::sunlight_height_at(int world_x, int world_z) {
    const int cx = floor_div_chunk(world_x, Config::chunk_size);
    const int cz = floor_div_chunk(world_z, Config::chunk_size);
    const uint64_t key = sunlight_column_key(cx, cz);
    auto it = m_sunlight_heightmap.find(key);
    if (it == m_sunlight_heightmap.end()) {
        refresh_sunlight_height_column(cx, cz);
        it = m_sunlight_heightmap.find(key);
    }
    const int lx = world_x - cx * Config::chunk_size;
    const int lz = world_z - cz * Config::chunk_size;
    return it->second.top[static_cast<size_t>(lz) * Config::chunk_size + lx];
}

void Chunk_Manager::queue_sunlight_rebuild(int chunk_x, int chunk_z) {
    // Nether and End have no sunlight. A full-column skylight pass in those
    // dimensions is pure wasted work (many thousands of voxels per arrival).
    if (m_world_generator && !m_world_generator->get_dimension().has_sky_light) return;
    m_columns_pending_sky_recompute.insert(sunlight_column_key(chunk_x, chunk_z));
}

void Chunk_Manager::queue_sunlight_edit(int world_x, int world_y, int world_z) {
    if (m_world_generator && !m_world_generator->get_dimension().has_sky_light) return;
    const uint64_t key = sunlight_world_column_key(world_x, world_z);
    auto [it, inserted] = m_pending_sky_edits.try_emplace(
        key, Pending_Sky_Edit{world_x, world_z, world_y, world_y});
    if (!inserted) {
        it->second.min_y = std::min(it->second.min_y, world_y);
        it->second.max_y = std::max(it->second.max_y, world_y);
    }
}

void Chunk_Manager::process_pending_sky_edits(size_t max_jobs) {
    if (m_pending_sky_edits.empty() || max_jobs == 0) return;

    const bool have_player = m_player_chunk.x != std::numeric_limits<int>::min();
    const auto start = std::chrono::steady_clock::now();
    size_t processed = 0;
    constexpr double budget_ms = 2.0;

    // Обычно за кадр обрабатывается одна правка. Вместо создания вектора и полной сортировки
    // всех ожидающих колонок выбираем ближайшую загруженную одним проходом по хеш-таблице.
    // Это не выделяет память и не сортирует отложенные правки в давно выгруженных областях.
    while (processed < max_jobs) {
        auto best = m_pending_sky_edits.end();
        int64_t best_score = std::numeric_limits<int64_t>::max();
        for (auto it = m_pending_sky_edits.begin(); it != m_pending_sky_edits.end(); ++it) {
            const Pending_Sky_Edit& candidate = it->second;
            const int cx = floor_div_chunk(candidate.world_x, Config::chunk_size);
            const int cz = floor_div_chunk(candidate.world_z, Config::chunk_size);
            bool column_loaded = false;
            for (int cy = Config::world_min_chunk_y; cy <= Config::world_max_chunk_y; ++cy) {
                if (get_chunk(cx, cy, cz)) { column_loaded = true; break; }
            }
            // Изменение в выгруженной колонке остаётся отложенным до её следующей загрузки.
            if (!column_loaded) continue;

            int64_t score = 0;
            if (have_player) {
                const int64_t dx = static_cast<int64_t>(cx) - m_player_chunk.x;
                const int64_t dz = static_cast<int64_t>(cz) - m_player_chunk.y;
                score = dx * dx + dz * dz;
            }
            if (score < best_score) {
                best_score = score;
                best = it;
            }
        }
        if (best == m_pending_sky_edits.end()) break;

        const Pending_Sky_Edit edit = best->second;
        m_pending_sky_edits.erase(best);
        const int cx = floor_div_chunk(edit.world_x, Config::chunk_size);
        const int cz = floor_div_chunk(edit.world_z, Config::chunk_size);
        const int lx = edit.world_x - cx * Config::chunk_size;
        const int lz = edit.world_z - cz * Config::chunk_size;
        const uint64_t chunk_column = sunlight_column_key(cx, cz);
        auto height_it = m_sunlight_heightmap.find(chunk_column);
        if (height_it == m_sunlight_heightmap.end()) {
            // Callers warm the old map before changing a block. This fallback handles
            // edits restored by external systems that bypassed that path.
            refresh_sunlight_height_column(cx, cz);
            height_it = m_sunlight_heightmap.find(chunk_column);
        }
        const int old_top = height_it->second.top[static_cast<size_t>(lz) * Config::chunk_size + lx];
        refresh_sunlight_height_column(cx, cz);
        const int new_top = m_sunlight_heightmap.at(chunk_column).top[
            static_cast<size_t>(lz) * Config::chunk_size + lx];

        constexpr int radius = Config::max_light_level;
        int y0 = edit.min_y - radius;
        int y1 = edit.max_y + radius;
        if (old_top != new_top) {
            y0 = std::min(y0, std::min(old_top, new_top) - radius);
            y1 = std::max(y1, std::max(old_top, new_top) + radius);
        }
        y0 = std::max(Config::world_min_y, y0);
        y1 = std::min(Config::world_max_y, y1);
        if (y0 <= y1) {
            relight_sky_light_box(edit.world_x - radius, y0, edit.world_z - radius,
                                  edit.world_x + radius, y1, edit.world_z + radius);
        }

        ++processed;
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= budget_ms) {
            break;
        }
    }
}

void Chunk_Manager::recompute_sky_lighting(
    const std::unordered_set<uint64_t>& changed_chunk_columns
) {
    OC_ZONE("ChunkMgr::recompute_sky_lighting");
    if (m_world_generator && !m_world_generator->get_dimension().has_sky_light) return;
    // Rebuild skylight only for the (chunk_x, chunk_z) columns that gained a newly loaded
    // chunk since the last call - NOT the whole currently loaded voxel volume.
    // IMPORTANT: an earlier version of this function rebuilt the entire loaded world every
    // time it ran, on the theory that it would only ever run once per load wave (see the
    // call site). Once it also had to run periodically as a fallback - so lighting can't
    // stay stuck dark while the request queue never quite empties, e.g. while the player
    // keeps walking - a full-world redo running several times a second is what made the
    // game hang and get killed by the OS. Scoping the final-value scan to just changed columns
    // keeps the cost proportional to newly streamed terrain and avoids dirtying unchanged meshes.
    if (changed_chunk_columns.empty()) {
        return;
    }

    // Отдельно храним чанки, где свет реально изменился, и чанки, чьи меши читают
    // изменённые граничные значения. Не добавляем все 6/26 соседей для каждого touched chunk.
    std::unordered_set<glm::ivec3, Chunk_Key_Hash> changed_chunks;
    std::unordered_set<glm::ivec3, Chunk_Key_Hash> dirty_chunks;
    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    auto note_changed_voxel = [&](int cx, int cy, int cz, int lx, int ly, int lz) {
        changed_chunks.insert({cx, cy, cz});
        dirty_chunks.insert({cx, cy, cz});
        if (lx == 0) dirty_chunks.insert({cx - 1, cy, cz});
        if (lx == Config::chunk_size - 1) dirty_chunks.insert({cx + 1, cy, cz});
        if (ly == 0) dirty_chunks.insert({cx, cy - 1, cz});
        if (ly == Config::chunk_height - 1) dirty_chunks.insert({cx, cy + 1, cz});
        if (lz == 0) dirty_chunks.insert({cx, cy, cz - 1});
        if (lz == Config::chunk_size - 1) dirty_chunks.insert({cx, cy, cz + 1});
    };
    auto note_whole_chunk = [&](int cx, int cy, int cz, const std::array<bool, 6>& changed_faces) {
        changed_chunks.insert({cx, cy, cz});
        dirty_chunks.insert({cx, cy, cz});
        if (changed_faces[0]) dirty_chunks.insert({cx - 1, cy, cz});
        if (changed_faces[1]) dirty_chunks.insert({cx + 1, cy, cz});
        if (changed_faces[2]) dirty_chunks.insert({cx, cy - 1, cz});
        if (changed_faces[3]) dirty_chunks.insert({cx, cy + 1, cz});
        if (changed_faces[4]) dirty_chunks.insert({cx, cy, cz - 1});
        if (changed_faces[5]) dirty_chunks.insert({cx, cy, cz + 1});
    };

    for (const uint64_t packed_cc : changed_chunk_columns) {
        const int cx = static_cast<int>(static_cast<int32_t>(packed_cc >> 32));
        const int cz = static_cast<int>(static_cast<int32_t>(packed_cc & 0xFFFFFFFFu));
        refresh_sunlight_height_column(cx, cz);
        const Sunlight_Height_Column& height_column = m_sunlight_heightmap.at(packed_cc);

        std::array<Chunk*, Config::world_height_chunks> vertical_chunks{};
        for (int cy = Config::world_min_chunk_y; cy <= Config::world_max_chunk_y; ++cy) {
            vertical_chunks[static_cast<size_t>(cy - Config::world_min_chunk_y)] = get_chunk(cx, cy, cz);
        }
        const auto [min_it, max_it] = std::minmax_element(height_column.top.begin(), height_column.top.end());
        const int min_top = *min_it;
        const int max_top = *max_it;
        const bool has_sky = !m_world_generator || m_world_generator->get_dimension().has_sky_light;

        for (int cy = Config::world_min_chunk_y; cy <= Config::world_max_chunk_y; ++cy) {
            Chunk* chunk = vertical_chunks[static_cast<size_t>(cy - Config::world_min_chunk_y)];
            if (!chunk) continue;
            const int chunk_bottom = std::max(Config::world_min_y, cy * Config::chunk_height);
            const int chunk_top = std::min(Config::world_max_y, cy * Config::chunk_height + Config::chunk_height - 1);
            if (!has_sky || min_top >= chunk_top) {
                // Весь чанк ниже верхних непрозрачных блоков — одним проходом по байтам
                // обнуляем только старший полубайт, сохраняя блочный свет.
                std::array<bool, 6> changed_faces{};
                if (chunk->set_all_sky_light(0u, changed_faces)) {
                    note_whole_chunk(cx, cy, cz, changed_faces);
                }
                continue;
            }
            if (max_top < chunk_bottom) {
                // Весь чанк выше карты высот: все его клетки имеют прямой доступ к небу.
                std::array<bool, 6> changed_faces{};
                if (chunk->set_all_sky_light(15u, changed_faces)) {
                    note_whole_chunk(cx, cy, cz, changed_faces);
                }
                continue;
            }

            // Только один (переходный) слой чанка обычно пересекает карту высот.
            // Блоки при этом не читаются: для каждого (x,z) порог Y уже есть в heightmap.
            for (int z = 0; z < Config::chunk_size; ++z) {
                for (int x = 0; x < Config::chunk_size; ++x) {
                    const int top = height_column.top[static_cast<size_t>(z) * Config::chunk_size + x];
                    for (int ly = 0; ly < Config::chunk_height; ++ly) {
                        const int wy = cy * Config::chunk_height + ly;
                        if (wy < Config::world_min_y || wy > Config::world_max_y) continue;
                        const uint8_t desired = (has_sky && wy > top) ? 15u : 0u;
                        if (chunk->get_sky_light(x, ly, z) == desired) continue;
                        chunk->set_sky_light(x, ly, z, desired);
                        note_changed_voxel(cx, cy, cz, x, ly, z);
                    }
                }
            }
        }
    }

    for (const auto& pos : changed_chunks) {
        if (Chunk* chunk = get_chunk(pos.x, pos.y, pos.z)) chunk->compact_light();
    }
    for (const auto& pos : dirty_chunks) {
        if (Chunk* chunk = get_chunk(pos.x, pos.y, pos.z)) chunk->mark_light_dirty();
    }
}

// ---------------------------------------------------------------------------------------------
// Блочный свет и свет неба: ЛОКАЛЬНЫЕ пересчёты.
//
// Раньше любая правка блока запускала пересчёт по ВСЕМ источникам света мира (по 125 чанков
// на источник, все они и их соседи помечались грязными) и перескан всей колонки чанков (около
// 2.6 млн чтений вокселей). Теперь правка пересчитывает только куб вокруг себя:
//  * свет от источника с яркостью <= max_light_level не уходит дальше max_light_level клеток,
//    поэтому правка меняет свет только внутри куба такого радиуса, а за ним значения верны и
//    служат «входящим» светом;
//  * грязными помечаются только чанки, где значение света реально изменилось.
// ---------------------------------------------------------------------------------------------
namespace {
    // Чанки, у которых сменился свет. Мешу нужен свет его собственных клеток и граничных клеток
    // шести соседей, поэтому клетка на стыке добавляет и соседа с этой стороны.
    struct Light_Dirty_Set {
        std::unordered_set<glm::ivec3, Chunk_Key_Hash> chunks;
        glm::ivec3 last{std::numeric_limits<int>::min()};

        void note(int cx, int cy, int cz, int lx, int ly, int lz) {
            const bool border = lx == 0 || lx == Config::chunk_size - 1 ||
                                ly == 0 || ly == Config::chunk_height - 1 ||
                                lz == 0 || lz == Config::chunk_size - 1;
            if (!border && last.x == cx && last.y == cy && last.z == cz) return;
            last = {cx, cy, cz};
            chunks.insert(last);
            if (lx == 0) chunks.insert({cx - 1, cy, cz});
            if (lx == Config::chunk_size - 1) chunks.insert({cx + 1, cy, cz});
            if (ly == 0) chunks.insert({cx, cy - 1, cz});
            if (ly == Config::chunk_height - 1) chunks.insert({cx, cy + 1, cz});
            if (lz == 0) chunks.insert({cx, cy, cz - 1});
            if (lz == Config::chunk_size - 1) chunks.insert({cx, cy, cz + 1});
        }
    };

    // Обходит чанки, пересекающие куб [x0..x1]x[y0..y1]x[z0..z1] (мировые координаты, включительно),
    // и отдаёт каждому локальные диапазоны. Чанк может быть nullptr (не загружен).
    template <class F>
    void for_each_chunk_in_box(Chunk_Manager& mgr, int x0, int y0, int z0, int x1, int y1, int z1, F&& f) {
        const int cx0 = floor_div_chunk(x0, Config::chunk_size), cx1 = floor_div_chunk(x1, Config::chunk_size);
        const int cy0 = floor_div_chunk(y0, Config::chunk_height), cy1 = floor_div_chunk(y1, Config::chunk_height);
        const int cz0 = floor_div_chunk(z0, Config::chunk_size), cz1 = floor_div_chunk(z1, Config::chunk_size);
        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cz = cz0; cz <= cz1; ++cz) {
                for (int cx = cx0; cx <= cx1; ++cx) {
                    const int bx = cx * Config::chunk_size;
                    const int by = cy * Config::chunk_height;
                    const int bz = cz * Config::chunk_size;
                    Chunk* chunk = mgr.get_chunk(cx, cy, cz);
                    f(chunk, cx, cy, cz,
                      std::max(x0, bx) - bx, std::min(x1, bx + Config::chunk_size - 1) - bx,
                      std::max(y0, by) - by, std::min(y1, by + Config::chunk_height - 1) - by,
                      std::max(z0, bz) - bz, std::min(z1, bz + Config::chunk_size - 1) - bz);
                }
            }
        }
    }

    inline Voxel_Cursor cursor_at(Chunk_Manager& mgr, int wx, int wy, int wz) {
        const int cx = floor_div_chunk(wx, Config::chunk_size);
        const int cy = floor_div_chunk(wy, Config::chunk_height);
        const int cz = floor_div_chunk(wz, Config::chunk_size);
        return {cx, cy, cz, wx - cx * Config::chunk_size, wy - cy * Config::chunk_height,
                wz - cz * Config::chunk_size, mgr.get_chunk(cx, cy, cz)};
    }

    struct Light_BFS_Node { Voxel_Cursor at; uint8_t level; };

    // Распространение блочного света: уровень падает на 1 за клетку, через непрозрачное не идёт.
    // Только ПОВЫШАЕТ значения. on_set вызывается для каждой изменённой клетки.
    template <class OnSet>
    void run_block_light_bfs(Chunk_Manager& mgr, Flat_Queue<Light_BFS_Node>& queue, OnSet&& on_set) {
        const bool* transparent = Block_Registry::get_instance().sky_transparent_table();
        while (!queue.empty()) {
            const Light_BFS_Node node = queue.front();
            queue.pop();
            if (node.level <= 1) continue;
            for (int d = 0; d < 6; ++d) {
                const Voxel_Cursor nc = step_cursor(node.at, k_dx6[d], k_dy6[d], k_dz6[d], mgr);
                if (!nc.chunk) continue;
                const Block_ID nid = static_cast<Block_ID>(nc.chunk->get_block(nc.lx, nc.ly, nc.lz));
                if (!transparent[nid]) continue;
                const auto new_level = static_cast<uint8_t>(node.level - 1);
                if (new_level <= nc.chunk->get_light(nc.lx, nc.ly, nc.lz)) continue;
                nc.chunk->set_light(nc.lx, nc.ly, nc.lz, new_level);
                on_set(nc);
                queue.push({nc, new_level});
            }
        }
    }

    // Ставит узел источника в очередь, если на этой позиции всё ещё стоит светящийся блок.
    inline bool seed_light_source(Chunk_Manager& mgr, const glm::ivec3& pos, Flat_Queue<Light_BFS_Node>& queue,
                                  Voxel_Cursor* out_cursor = nullptr) {
        const uint8_t* emission = Block_Registry::get_instance().light_emission_table();
        const Voxel_Cursor c = cursor_at(mgr, pos.x, pos.y, pos.z);
        if (!c.chunk) return false;
        const int level = emission[static_cast<Block_ID>(c.chunk->get_block(c.lx, c.ly, c.lz))];
        if (level <= 0) return false;
        if (c.chunk->get_light(c.lx, c.ly, c.lz) < level) c.chunk->set_light(c.lx, c.ly, c.lz, static_cast<uint8_t>(level));
        queue.push({c, static_cast<uint8_t>(level)});
        if (out_cursor) *out_cursor = c;
        return true;
    }
}

void Chunk_Manager::relight_sky_light_box(int x0, int y0, int z0, int x1, int y1, int z1) {
    x0 = std::max(x0, std::numeric_limits<int>::min() + 16);
    x1 = std::min(x1, std::numeric_limits<int>::max() - 16);
    y0 = std::max(Config::world_min_y, y0);
    y1 = std::min(Config::world_max_y, y1);
    if (x0 > x1 || y0 > y1 || z0 > z1) return;

    const int nx = x1 - x0 + 1;
    const int ny = y1 - y0 + 1;
    const int nz = z1 - z0 + 1;
    auto at = [&](int x, int y, int z) {
        return (static_cast<size_t>(y - y0) * static_cast<size_t>(nz) +
                static_cast<size_t>(z - z0)) * static_cast<size_t>(nx) +
               static_cast<size_t>(x - x0);
    };
    auto in_box = [&](const Voxel_Cursor& c) {
        const int wx = c.cx * Config::chunk_size + c.lx;
        const int wy = c.cy * Config::chunk_height + c.ly;
        const int wz = c.cz * Config::chunk_size + c.lz;
        return wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1 && wz >= z0 && wz <= z1;
    };

    // Снимок старого света нужен, чтобы помечать только чанки, в которых конечный свет
    // действительно поменялся. Само очищение не вызывает mesh rebuild.
    static thread_local std::vector<uint8_t> old_sky;
    old_sky.assign(static_cast<size_t>(nx) * static_cast<size_t>(ny) * static_cast<size_t>(nz), 0);
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int bx = cx * Config::chunk_size;
            const int by = cy * Config::chunk_height;
            const int bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t value = chunk->get_sky_light(lx, ly, lz);
                        old_sky[at(bx + lx, by + ly, bz + lz)] = value;
                        if (value != 0) chunk->set_sky_light(lx, ly, lz, 0);
                    }
                }
            }
        });

    // Прямой солнечный свет восстанавливается из 2D heightmap. На каждый (x,z) ищется
    // только одна высота, а не выполняется повторный проход по блокам вверх от каждого
    // затронутого вокселя.
    static thread_local std::vector<int16_t> direct_top;
    direct_top.resize(static_cast<size_t>(nx) * static_cast<size_t>(nz));
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            direct_top[static_cast<size_t>(z - z0) * static_cast<size_t>(nx) +
                       static_cast<size_t>(x - x0)] = static_cast<int16_t>(sunlight_height_at(x, z));
        }
    }
    const bool has_sky = !m_world_generator || m_world_generator->get_dimension().has_sky_light;
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int by = cy * Config::chunk_height;
            for (int lz = za; lz <= zb; ++lz) {
                const int wz = cz * Config::chunk_size + lz;
                for (int lx = xa; lx <= xb; ++lx) {
                    const int wx = cx * Config::chunk_size + lx;
                    const int top = direct_top[static_cast<size_t>(wz - z0) * static_cast<size_t>(nx) +
                                               static_cast<size_t>(wx - x0)];
                    for (int ly = ya; ly <= yb; ++ly) {
                        const int wy = by + ly;
                        const uint8_t direct = (has_sky && wy > top) ? 15u : 0u;
                        if (direct != 0) chunk->set_sky_light(lx, ly, lz, direct);
                    }
                }
            }
        });

    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    Flat_Queue<Light_BFS_Node> queue;
    // Обычно пересчитывается коробка 31x31x31. Предварительное резервирование избавляет
    // BFS от серии мелких realloc во время первого распространения после правки блока.
    queue.data.reserve(std::min(old_sky.size(), static_cast<size_t>(32768)));
    static constexpr int hdx[4] = {1, -1, 0, 0};
    static constexpr int hdz[4] = {0, 0, 1, -1};
    auto try_seed = [&](const Voxel_Cursor& here, uint8_t level) {
        for (int d = 0; d < 4; ++d) {
            const Voxel_Cursor neighbor = step_cursor(here, hdx[d], 0, hdz[d], *this);
            if (!neighbor.chunk) continue;
            if (neighbor.chunk->get_sky_light(neighbor.lx, neighbor.ly, neighbor.lz) >= level - 1) continue;
            const Block_ID neighbor_id = static_cast<Block_ID>(
                neighbor.chunk->get_block(neighbor.lx, neighbor.ly, neighbor.lz));
            if (sky_transparent[neighbor_id]) {
                queue.push({here, level});
                return;
            }
        }
    };

    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t level = chunk->get_sky_light(lx, ly, lz);
                        if (level > 1) try_seed(Voxel_Cursor{cx, cy, cz, lx, ly, lz, chunk}, level);
                    }
                }
            }
        });

    // Сохранённый свет за границей коробки не очищался — он служит входящим источником.
    auto shell = [&](int wx, int wy, int wz, int dx, int dy, int dz) {
        if (wy < Config::world_min_y || wy > Config::world_max_y) return;
        const Voxel_Cursor from = cursor_at(*this, wx, wy, wz);
        if (!from.chunk) return;
        const uint8_t level = from.chunk->get_sky_light(from.lx, from.ly, from.lz);
        if (level <= 1) return;
        const Voxel_Cursor to = step_cursor(from, dx, dy, dz, *this);
        if (!to.chunk) return;
        const Block_ID id = static_cast<Block_ID>(to.chunk->get_block(to.lx, to.ly, to.lz));
        if (to.chunk->get_sky_light(to.lx, to.ly, to.lz) <
            Sky_Light_Rules::propagate(level, dy < 0, sky_transparent[id])) {
            queue.push({from, level});
        }
    };
    for (int y = y0; y <= y1; ++y) {
        for (int z = z0; z <= z1; ++z) {
            shell(x0 - 1, y, z, 1, 0, 0);
            shell(x1 + 1, y, z, -1, 0, 0);
        }
        for (int x = x0; x <= x1; ++x) {
            shell(x, y, z0 - 1, 0, 0, 1);
            shell(x, y, z1 + 1, 0, 0, -1);
        }
    }
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            shell(x, y0 - 1, z, 0, 1, 0);
            shell(x, y1 + 1, z, 0, -1, 0);
        }
    }

    Light_Dirty_Set dirty;
    while (!queue.empty()) {
        const Light_BFS_Node node = queue.front();
        queue.pop();
        if (node.level <= 1) continue;
        for (int d = 0; d < 6; ++d) {
            const Voxel_Cursor neighbor = step_cursor(node.at, k_dx6[d], k_dy6[d], k_dz6[d], *this);
            if (!neighbor.chunk) continue;
            const Block_ID id = static_cast<Block_ID>(
                neighbor.chunk->get_block(neighbor.lx, neighbor.ly, neighbor.lz));
            if (!sky_transparent[id]) continue;
            const uint8_t next = Sky_Light_Rules::propagate(node.level, k_dy6[d] < 0, sky_transparent[id]);
            if (next <= neighbor.chunk->get_sky_light(neighbor.lx, neighbor.ly, neighbor.lz)) continue;
            neighbor.chunk->set_sky_light(neighbor.lx, neighbor.ly, neighbor.lz, next);
            if (!in_box(neighbor)) {
                dirty.note(neighbor.cx, neighbor.cy, neighbor.cz,
                           neighbor.lx, neighbor.ly, neighbor.lz);
            }
            queue.push({neighbor, next});
        }
    }

    // Только фактически изменившийся свет в регионе и за его границей делает меш грязным.
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int bx = cx * Config::chunk_size;
            const int by = cy * Config::chunk_height;
            const int bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        if (chunk->get_sky_light(lx, ly, lz) != old_sky[at(bx + lx, by + ly, bz + lz)]) {
                            dirty.note(cx, cy, cz, lx, ly, lz);
                        }
                    }
                }
            }
            chunk->compact_light();
        });

    for (const glm::ivec3& pos : dirty.chunks) {
        if (Chunk* chunk = get_chunk(pos.x, pos.y, pos.z)) chunk->mark_light_dirty();
    }
}

void Chunk_Manager::add_light_source(const glm::ivec3& world_pos) {
    const glm::ivec3 key = get_chunk_coords_for_world(world_pos.x, world_pos.y, world_pos.z);
    const uint16_t local_index = light_source_index(
        world_pos.x - key.x * Config::chunk_size,
        world_pos.y - key.y * Config::chunk_height,
        world_pos.z - key.z * Config::chunk_size);
    std::vector<uint16_t>& bucket = m_light_sources[key];
    // Buckets are naturally sorted during the streaming scan; keep that order
    // on edits to avoid an O(lava_cells) linear search for every flowing source.
    const auto it = std::lower_bound(bucket.begin(), bucket.end(), local_index);
    if (it == bucket.end() || *it != local_index) bucket.insert(it, local_index);
}

void Chunk_Manager::remove_light_source(const glm::ivec3& world_pos) {
    const glm::ivec3 key = get_chunk_coords_for_world(world_pos.x, world_pos.y, world_pos.z);
    const auto it = m_light_sources.find(key);
    if (it == m_light_sources.end()) return;
    const uint16_t local_index = light_source_index(
        world_pos.x - key.x * Config::chunk_size,
        world_pos.y - key.y * Config::chunk_height,
        world_pos.z - key.z * Config::chunk_size);
    std::vector<uint16_t>& bucket = it->second;
    const auto entry = std::lower_bound(bucket.begin(), bucket.end(), local_index);
    if (entry != bucket.end() && *entry == local_index) bucket.erase(entry);
    if (bucket.empty()) m_light_sources.erase(it);
}

void Chunk_Manager::relight_block_light_near(const glm::ivec3& p) {
    OC_ZONE("ChunkMgr::relight_block_light_near");
    // Свет источника (<= max_light_level) за N шагов даёт max_light_level - N, поэтому правка в p
    // может изменить клетки не дальше чем в max_light_level - 1 от себя; берём радиус с запасом.
    constexpr int r = Config::max_light_level;
    relight_block_light_box(p.x - r, std::max(Config::world_min_y, p.y - r), p.z - r,
                            p.x + r, std::min(Config::world_max_y, p.y + r), p.z + r);
}

void Chunk_Manager::relight_block_light_box(int x0, int y0, int z0, int x1, int y1, int z1) {
    const int nx = x1 - x0 + 1, ny = y1 - y0 + 1, nz = z1 - z0 + 1;
    auto at = [&](int x, int y, int z) {
        return (static_cast<size_t>(y - y0) * nz + static_cast<size_t>(z - z0)) * nx + static_cast<size_t>(x - x0);
    };
    auto in_box = [&](const Voxel_Cursor& c) {
        const int wx = c.cx * Config::chunk_size + c.lx;
        const int wy = c.cy * Config::chunk_height + c.ly;
        const int wz = c.cz * Config::chunk_size + c.lz;
        return wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1 && wz >= z0 && wz <= z1;
    };

    // 1. Снимок прежних значений (чтобы потом найти реально изменившиеся клетки) и очистка куба.
    static thread_local std::vector<uint8_t> old_light;
    old_light.assign(static_cast<size_t>(nx) * ny * nz, 0);
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* c, int cx, int cy, int cz, int xa, int xb, int ya, int yb, int za, int zb) {
            if (!c) return;
            const int bx = cx * Config::chunk_size, by = cy * Config::chunk_height, bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly)
                for (int lz = za; lz <= zb; ++lz)
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t v = c->get_light(lx, ly, lz);
                        old_light[at(bx + lx, by + ly, bz + lz)] = v;
                        if (v) c->set_light(lx, ly, lz, 0);
                    }
        });

    Flat_Queue<Light_BFS_Node> queue;

    // 2a. Источники внутри куба.
    {
        const int cx0 = floor_div_chunk(x0, Config::chunk_size), cx1 = floor_div_chunk(x1, Config::chunk_size);
        const int cy0 = floor_div_chunk(y0, Config::chunk_height), cy1 = floor_div_chunk(y1, Config::chunk_height);
        const int cz0 = floor_div_chunk(z0, Config::chunk_size), cz1 = floor_div_chunk(z1, Config::chunk_size);
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cz = cz0; cz <= cz1; ++cz)
                for (int cx = cx0; cx <= cx1; ++cx) {
                    const auto it = m_light_sources.find({cx, cy, cz});
                    if (it == m_light_sources.end()) continue;
                    for (const uint16_t source : it->second) {
                        const glm::ivec3 world = light_source_world(cx, cy, cz, source);
                        if (world.x < x0 || world.x > x1 || world.y < y0 || world.y > y1 ||
                            world.z < z0 || world.z > z1) continue;
                        seed_light_source(*this, world, queue);
                    }
                }
    }

    // 2b. Свет, входящий в куб снаружи: клетки сразу за гранью куба не менялись, их значения верны.
    auto inflow = [&](int wx, int wy, int wz) {
        if (wy < Config::world_min_y || wy > Config::world_max_y) return;
        const Voxel_Cursor c = cursor_at(*this, wx, wy, wz);
        if (!c.chunk) return;
        const uint8_t level = c.chunk->get_light(c.lx, c.ly, c.lz);
        if (level > 1) queue.push({c, level});
    };
    for (int y = y0; y <= y1; ++y) {
        for (int z = z0; z <= z1; ++z) { inflow(x0 - 1, y, z); inflow(x1 + 1, y, z); }
        for (int x = x0; x <= x1; ++x) { inflow(x, y, z0 - 1); inflow(x, y, z1 + 1); }
    }
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) { inflow(x, y0 - 1, z); inflow(x, y1 + 1, z); }

    // 3. Распространение. Клетки вне куба менялись бы только при неконсистентных данных, но
    // отметить их всё равно нужно.
    Light_Dirty_Set dirty;
    run_block_light_bfs(*this, queue, [&](const Voxel_Cursor& c) {
        if (!in_box(c)) dirty.note(c.cx, c.cy, c.cz, c.lx, c.ly, c.lz);
    });

    // 4. Что изменилось внутри куба — те чанки и пересобираем.
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* c, int cx, int cy, int cz, int xa, int xb, int ya, int yb, int za, int zb) {
            if (!c) return;
            const int bx = cx * Config::chunk_size, by = cy * Config::chunk_height, bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly)
                for (int lz = za; lz <= zb; ++lz)
                    for (int lx = xa; lx <= xb; ++lx) {
                        if (c->get_light(lx, ly, lz) != old_light[at(bx + lx, by + ly, bz + lz)]) {
                            dirty.note(cx, cy, cz, lx, ly, lz);
                        }
                    }
            c->compact_light();   // выровнявшийся свет снова занимает 1 байт, а не 32 КБ
        });
    for (const glm::ivec3& key : dirty.chunks) {
        if (Chunk* chunk = get_chunk(key.x, key.y, key.z)) chunk->mark_light_dirty();
    }
}

void Chunk_Manager::relight_block_light_new_chunks(size_t max_chunks) {
    OC_ZONE("ChunkMgr::relight_block_light_new_chunks");
    if (m_chunks_pending_block_light.empty() || max_chunks == 0) return;
    // Keep block-light propagation frame-bounded while chunks stream in. Any remainder stays
    // queued for the next update instead of creating a single large BFS burst.
    const size_t count = std::min(max_chunks, m_chunks_pending_block_light.size());
    std::vector<glm::ivec3> pending;
    pending.reserve(count);
    for (size_t i = 0; i < count; ++i) pending.push_back(m_chunks_pending_block_light[i]);
    m_chunks_pending_block_light.erase(m_chunks_pending_block_light.begin(),
        m_chunks_pending_block_light.begin() + static_cast<std::ptrdiff_t>(count));

    Flat_Queue<Light_BFS_Node> queue;
    Light_Dirty_Set dirty;
    static constexpr glm::ivec3 k_faces[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};

    for (const glm::ivec3& pos : pending) {
        Chunk* chunk = get_chunk(pos.x, pos.y, pos.z);
        if (!chunk) continue;

        // A Nether sea can contain thousands of lava emitters per chunk. First set
        // every emitter's OWN light, then enqueue only the boundary emitters that
        // can actually illuminate a dimmer transparent neighbour. Enqueuing all
        // buried emitters into BFS caused massive CPU stalls during streaming.
        if (const auto it = m_light_sources.find(pos); it != m_light_sources.end()) {
            const uint8_t* emission = Block_Registry::get_instance().light_emission_table();
            const bool* transparent = Block_Registry::get_instance().sky_transparent_table();
            bool changed_self = false;
            for (const uint16_t source : it->second) {
                const glm::ivec3 local = light_source_local(source);
                const uint8_t level = emission[static_cast<Block_ID>(
                    chunk->get_block(local.x, local.y, local.z))];
                if (level != 0u && chunk->get_light(local.x, local.y, local.z) < level) {
                    chunk->set_light(local.x, local.y, local.z, level);
                    changed_self = true;
                }
            }
            if (changed_self) dirty.note(pos.x, pos.y, pos.z, 0, 0, 0);
            for (const uint16_t source : it->second) {
                const glm::ivec3 local = light_source_local(source);
                const uint8_t level = emission[static_cast<Block_ID>(
                    chunk->get_block(local.x, local.y, local.z))];
                if (level <= 1u) continue;
                const Voxel_Cursor c{pos.x, pos.y, pos.z, local.x, local.y, local.z, chunk};
                bool can_spread = false;
                for (int side = 0; side < 6; ++side) {
                    const Voxel_Cursor nb = step_cursor(c, k_dx6[side], k_dy6[side], k_dz6[side], *this);
                    if (!nb.chunk) continue;
                    const Block_ID id = static_cast<Block_ID>(
                        nb.chunk->get_block(nb.lx, nb.ly, nb.lz));
                    if (transparent[id] && nb.chunk->get_light(nb.lx, nb.ly, nb.lz) < level - 1u) {
                        can_spread = true;
                        break;
                    }
                }
                if (can_spread) queue.push({c, level});
            }
        }

        // A locally propagated chunk may already have lit face cells that the
        // emitter BFS cannot reach (equal levels are not re-enqueued). Seed both
        // directions of every loaded seam, even for chunks without emitters.
        // Only enqueue a source if the facing receiver can actually increase.
        const bool* transparent = Block_Registry::get_instance().sky_transparent_table();
        for (unsigned face=0;face<6;++face) {
            const glm::ivec3 d=k_faces[face];
            Chunk* nb=get_chunk(pos.x+d.x,pos.y+d.y,pos.z+d.z);
            if(!nb) continue;
            Generation_Light_Propagation::for_each_face_pair(face,[&](size_t a,size_t b){
                const int ax=int(a&31u),ay=int(a>>10u),az=int((a>>5u)&31u);
                const int bx=int(b&31u),by=int(b>>10u),bz=int((b>>5u)&31u);
                const uint8_t la=chunk->get_light(ax,ay,az),lb=nb->get_light(bx,by,bz);
                if(Generation_Light_Propagation::can_cross(la,lb) &&
                    transparent[static_cast<Block_ID>(nb->get_block(bx,by,bz))])
                    queue.push({Voxel_Cursor{pos.x,pos.y,pos.z,ax,ay,az,chunk},la});
                if(Generation_Light_Propagation::can_cross(lb,la) &&
                    transparent[static_cast<Block_ID>(chunk->get_block(ax,ay,az))])
                    queue.push({Voxel_Cursor{pos.x+d.x,pos.y+d.y,pos.z+d.z,bx,by,bz,nb},lb});
            });
        }
    }

    run_block_light_bfs(*this, queue, [&](const Voxel_Cursor& c) {
        dirty.note(c.cx, c.cy, c.cz, c.lx, c.ly, c.lz);
    });

    for (const glm::ivec3& key : dirty.chunks) {
        if (Chunk* chunk = get_chunk(key.x, key.y, key.z)) {
            chunk->mark_light_dirty();
            chunk->compact_light();
        }
    }
}


namespace {
// Отсечение укрытий по связности граничных позиций секций (см. Section_Connectivity). Узел обхода — компонента
// прозрачных клеток секции, касающаяся её границы (у Open-секции одна на всю границу). Переход в соседнюю секцию
// идёт только через совпадающие позиции общей грани, поэтому полости, закрытые камнем, не склеиваются с воздухом
// камеры. Секция видна, если в неё вошли или к ней примыкает достижимый воздух: её грань, обращённая к воздуху,
// рисуется, даже если сама секция непроходима. Выход из секции ограничен монотонным правилом (см. leave_ok): путь
// от камеры не возвращается к её плоскости по оси, как и прямой луч.
// Грани: 0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z; противоположная — f ^ 1.
// Обход идёт по сетке чанков загруженной области с рамкой в один чанк: соседи находятся сдвигом индекса, без
// делений и проверок границ. Рамка и чанки вне области не разворачиваются, но касание к ним учитывается.
constexpr int kReachSections = Config::chunk_section_count;
// Потолок размера сетки в чанках (с рамкой): при большей загруженной области отсечение выключается.
constexpr int64_t kReachMaxChunks = int64_t{1} << 16;

// Связность секции вне загруженной области: через неё не проходят (Closed), но её грань видна от воздуха.
const Chunk_Meshes& outside_meshes() {
    static const Chunk_Meshes meshes = [] {
        Chunk_Meshes m;
        for (Chunk_Section_Range& range : m.sections) range.conn.kind = Section_Connectivity::Kind::Closed;
        return m;
    }();
    return meshes;
}

// Состояние обхода. Живёт между кадрами: поколения (gen) вместо очистки массивов на каждый кадр. Вместе с ним
// хранится ключ кэша: результат зависит только от секции камеры и состояния мира (набор чанков, версии мешей).
struct Reach_Scratch {
    struct Node {
        int sec;
        int comp;
    };
    uint32_t gen = 0;
    glm::ivec3 origin{0};                 // минимальный чанк области
    int dim_x = 0, dim_y = 0, dim_z = 0;  // размер сетки с рамкой, в чанках
    // По чанкам сетки: nullptr — чанка нет внутри области (открыто), outside_meshes() — рамка.
    std::vector<const Chunk_Meshes*> chunks;
    std::vector<uint32_t> reached_gen;  // == gen: секция касается достижимого воздуха или посещена
    std::vector<uint32_t> visit_gen;    // == gen: маска visit_bits секции актуальна
    std::vector<uint64_t> visit_bits;   // 256 бит на секцию: посещённые компоненты
    std::vector<Node> queue;
    // Ключ кэша и его результат (enabled: отсечение применяется).
    bool key_valid = false;
    bool key_enabled = false;
    const void* key_owner = nullptr;
    uint64_t key_set_epoch = 0;
    uint64_t key_conn_epoch = 0;
    glm::ivec3 key_camera_chunk{0};
    int key_camera_section = 0;

    int chunk_index(int x, int y, int z) const {
        return ((y - origin.y + 1) * dim_z + (z - origin.z + 1)) * dim_x + (x - origin.x + 1);
    }
};

// Начало кадра: размеры массивов и новое поколение; очередь пуста.
void begin_frame(Reach_Scratch& s, size_t sections) {
    if (s.reached_gen.size() < sections) {
        s.reached_gen.assign(sections, 0);
        s.visit_gen.assign(sections, 0);
        s.visit_bits.assign(sections * 4, 0);
    }
    if (++s.gen == 0) {  // переполнение поколения (через 2^32 кадров): сбрасываем метки
        std::fill(s.reached_gen.begin(), s.reached_gen.end(), uint32_t{0});
        std::fill(s.visit_gen.begin(), s.visit_gen.end(), uint32_t{0});
        s.gen = 1;
    }
    s.queue.clear();
}

// Отмечает компоненту comp секции посещённой; false — она уже посещена в этом кадре.
bool visit(Reach_Scratch& s, int sec, int comp) {
    const size_t i = static_cast<size_t>(sec);
    if (s.visit_gen[i] != s.gen) {
        s.visit_gen[i] = s.gen;
        std::fill_n(s.visit_bits.begin() + static_cast<std::ptrdiff_t>(i * 4), 4, uint64_t{0});
    }
    uint64_t& word = s.visit_bits[i * 4 + (static_cast<size_t>(comp) >> 6)];
    const uint64_t bit = uint64_t{1} << (comp & 63);
    if (word & bit) return false;
    word |= bit;
    return true;
}

// Связность секции: нет чанка внутри области — открыта; рамка — закрыта (см. outside_meshes).
const Section_Connectivity& connectivity_of(const Chunk_Meshes* chunk, int section) {
    static const Section_Connectivity open{};
    return chunk ? chunk->sections[section].conn : open;
}

// Есть ли общий бит у двух масок граней (одинаковая локальная индексация позиций соседних граней).
bool masks_overlap(const uint64_t* a, const uint64_t* b, int words) {
    for (int w = 0; w < words; ++w) {
        if (a[w] & b[w]) return true;
    }
    return false;
}

// Маска позиций компоненты comp на грани f; nullptr — компонента грани не касается.
const uint64_t* face_mask(const Section_Connectivity& k, int f, int comp) {
    for (uint16_t i = k.face_begin[f]; i < k.face_begin[f + 1]; ++i) {
        if (k.face_comps[i].comp == comp) return &k.masks[k.face_comps[i].mask];
    }
    return nullptr;
}

// Полный пересчёт достижимости от секции камеры (camera_chunk, camera_section) в s. false — отсечение не
// применяется (камера вне области, в запертой секции или область слишком большая): рисуется всё, как раньше.
bool compute_section_reach(const std::vector<std::pair<glm::ivec3, Chunk*>>& loaded,
                           const glm::ivec3& camera_chunk, int camera_section, Reach_Scratch& s) {
    if (loaded.empty()) return false;
    glm::ivec3 lo = loaded.front().first;
    glm::ivec3 hi = lo;
    for (const auto& entry : loaded) {
        lo = glm::min(lo, entry.first);
        hi = glm::max(hi, entry.first);
    }
    const glm::ivec3 box = hi - lo + 1;
    const int64_t chunk_count = int64_t{box.x + 2} * (box.y + 2) * (box.z + 2);
    if (chunk_count > kReachMaxChunks) return false;

    // Камера вне загруженной области: отсечение не работает.
    const glm::ivec3 rel = camera_chunk - lo;
    if (rel.x < 0 || rel.y < 0 || rel.z < 0 || rel.x >= box.x || rel.y >= box.y || rel.z >= box.z) return false;

    s.origin = lo;
    s.dim_x = box.x + 2;
    s.dim_y = box.y + 2;
    s.dim_z = box.z + 2;
    begin_frame(s, static_cast<size_t>(chunk_count) * kReachSections);

    // Рамка закрыта; внутри области чанк по умолчанию отсутствует (открыто), затем — загруженные чанки.
    s.chunks.assign(static_cast<size_t>(chunk_count), &outside_meshes());
    for (int y = lo.y; y <= hi.y; ++y)
        for (int z = lo.z; z <= hi.z; ++z)
            for (int x = lo.x; x <= hi.x; ++x)
                s.chunks[s.chunk_index(x, y, z)] = nullptr;
    for (const auto& entry : loaded) {
        const glm::ivec3& k = entry.first;
        s.chunks[s.chunk_index(k.x, k.y, k.z)] = &entry.second->get_meshes();
    }
    const int camera_index = s.chunk_index(camera_chunk.x, camera_chunk.y, camera_chunk.z);
    // Камера в секции без проходимых граничных клеток: с неё не видно, что за секцией, отсечение выключено.
    if (connectivity_of(s.chunks[camera_index], camera_section).kind == Section_Connectivity::Kind::Closed) {
        return false;
    }

    // Сдвиги индекса секции к соседям: чанк ±X — на 4, ±Z — на строку сетки, ±Y — на слой; секции внутри чанка
    // соседствуют по Y на 1, а переход на соседний чанк по Y — на начало его секции 0 (или 3).
    const int stride_x = kReachSections;
    const int stride_z = kReachSections * s.dim_x;
    const int stride_y = kReachSections * s.dim_x * s.dim_z;
    const int top = kReachSections - 1;
    const auto neighbor = [&](int sec, int f) -> int {
        const int sub = sec % kReachSections;
        switch (f) {
            case 0: return sec + stride_x;
            case 1: return sec - stride_x;
            case 2: return sub < top ? sec + 1 : sec + stride_y - top;
            case 3: return sub > 0 ? sec - 1 : sec - stride_y + top;
            case 4: return sec + stride_z;
            default: return sec - stride_z;  // 5
        }
    };
    const auto connectivity = [&](int sec) -> const Section_Connectivity& {
        return connectivity_of(s.chunks[sec / kReachSections], sec % kReachSections);
    };
    const auto touch = [&](int sec) { s.reached_gen[sec] = s.gen; };
    // Узел (секция, компонента) обрабатывается один раз; вход в секцию делает её видимой.
    const auto push = [&](int sec, int comp) {
        if (!visit(s, sec, comp)) return;
        s.reached_gen[sec] = s.gen;
        s.queue.push_back({sec, comp});
    };
    // Вход через всю грань g: у нас все позиции этой грани проходимы, поэтому входим в каждую компоненту соседа,
    // которая касается грани g; воздух соседа (Open) — одним входом.
    const auto enter_all = [&](int sec, const Section_Connectivity& k, int g) {
        if (k.kind == Section_Connectivity::Kind::Open) {
            push(sec, 0);
        } else if (k.kind == Section_Connectivity::Kind::Mixed) {
            for (uint16_t i = k.face_begin[g]; i < k.face_begin[g + 1]; ++i) push(sec, k.face_comps[i].comp);
        }
    };

    // Монотонность: прямой луч из глаза движется по каждой оси в одну сторону, поэтому путь, по которому видно,
    // не возвращается к плоскости камеры. Выход из секции через грань f разрешён, если по её оси секция не лежит
    // с той стороны от камеры, куда ведёт грань (смещение 0 — по обе стороны). Смещения — по индексам секций.
    const int dims_xz = s.dim_x * s.dim_z;
    const int cam_px = camera_index % s.dim_x;
    const int cam_pz = (camera_index / s.dim_x) % s.dim_z;
    const int cam_ys = (camera_index / dims_xz) * kReachSections + camera_section;
    const auto leave_ok = [&](int sec, int f) -> bool {
        const int ci = sec / kReachSections;
        const int sub = sec % kReachSections;
        int off = 0;
        switch (f >> 1) {  // 0: ось X (грани 0, 1), 1: Y (грани 2, 3), 2: Z (грани 4, 5)
            case 0: off = ci % s.dim_x - cam_px; break;
            case 1: off = (ci / dims_xz) * kReachSections + sub - cam_ys; break;
            default: off = (ci / s.dim_x) % s.dim_z - cam_pz; break;
        }
        const int dir = (f & 1) ? -1 : +1;  // чётные грани ведут в +, нечётные — в -
        const int side = (off > 0) - (off < 0);
        return side == 0 || side == dir;
    };

    // Старт: камера внутри своей секции. Open — вся секция; Mixed — все её компоненты, касающиеся границы
    // (клетки камеры по компонентам не различаем: это верхняя граница видимости).
    const int start = camera_index * kReachSections + camera_section;
    touch(start);
    const Section_Connectivity& cam = connectivity(start);
    if (cam.kind == Section_Connectivity::Kind::Open) {
        push(start, 0);
    } else {
        for (int comp = 0; comp < cam.comp_count; ++comp) push(start, comp);
    }

    for (size_t head = 0; head < s.queue.size(); ++head) {
        const Reach_Scratch::Node node = s.queue[head];
        const Section_Connectivity& c = connectivity(node.sec);
        if (c.kind == Section_Connectivity::Kind::Open) {
            for (int f = 0; f < 6; ++f) {
                if (!leave_ok(node.sec, f)) continue;
                const int n = neighbor(node.sec, f);
                touch(n);
                enter_all(n, connectivity(n), f ^ 1);
            }
        } else {
            // Компонента касается граней, на которых есть её позиции. За каждой такой гранью — сосед: касание
            // к нему есть всегда, а вход — в компоненты соседа, у которых есть позиция на той же локальной
            // позиции грани (пересечение масок).
            for (int f = 0; f < 6; ++f) {
                const uint64_t* mine = face_mask(c, f, node.comp);
                if (!mine || !leave_ok(node.sec, f)) continue;
                const int n = neighbor(node.sec, f);
                touch(n);
                const Section_Connectivity& nc = connectivity(n);
                if (nc.kind == Section_Connectivity::Kind::Open) {
                    push(n, 0);
                } else if (nc.kind == Section_Connectivity::Kind::Mixed) {
                    for (uint16_t i = nc.face_begin[f ^ 1]; i < nc.face_begin[(f ^ 1) + 1]; ++i) {
                        const Section_Connectivity::Face_Comp& e = nc.face_comps[i];
                        if (masks_overlap(mine, &nc.masks[e.mask], Section_Boundary::kFaceWords[f])) {
                            push(n, e.comp);
                        }
                    }
                }
            }
        }
    }
    return true;
}

// Достижимость от камеры. Результат кэшируется: пока секция камеры, набор чанков и связность не менялись, обход
// не пересчитывается (в том числе при движении внутри секции и при взгляде по сторонам).
bool build_section_reach(const std::vector<std::pair<glm::ivec3, Chunk*>>& loaded,
                         const glm::vec3& camera_position, uint64_t set_epoch, const void* owner,
                         Reach_Scratch& s) {
    const glm::ivec3 camera_chunk(
        static_cast<int>(std::floor(camera_position.x / Config::chunk_size)),
        static_cast<int>(std::floor(camera_position.y / Config::chunk_height)),
        static_cast<int>(std::floor(camera_position.z / Config::chunk_size)));
    const int local_y = static_cast<int>(std::floor(camera_position.y)) - camera_chunk.y * Config::chunk_height;
    const int camera_section = std::clamp(local_y / Config::chunk_section_height, 0, kReachSections - 1);

    // Эпоха связности читается до пересчёта: если связность поменяется во время него, ключ устареет.
    const uint64_t conn_epoch = current_connectivity_epoch();
    if (s.key_valid && s.key_owner == owner && s.key_set_epoch == set_epoch && s.key_conn_epoch == conn_epoch &&
        s.key_camera_chunk == camera_chunk && s.key_camera_section == camera_section) {
        return s.key_enabled;
    }
    s.key_valid = true;
    s.key_owner = owner;
    s.key_set_epoch = set_epoch;
    s.key_conn_epoch = conn_epoch;
    s.key_camera_chunk = camera_chunk;
    s.key_camera_section = camera_section;
    s.key_enabled = compute_section_reach(loaded, camera_chunk, camera_section, s);
    return s.key_enabled;
}

// Секция видна от камеры: касается достижимого воздуха или посещена в этом кадре.
bool is_reached(const Reach_Scratch& s, const glm::ivec3& key, int section) {
    const size_t sec = static_cast<size_t>(s.chunk_index(key.x, key.y, key.z)) * kReachSections + section;
    return s.reached_gen[sec] == s.gen;
}
} // namespace

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
void Chunk_Manager::set_vulkan_worldgen(OptiCraft::Vulkan::VulkanFrameRuntime* runtime){
    if(runtime==m_vk_worldgen_runtime)return;
    m_vk_worldgen_ready.store(false);
    if(m_vk_worldgen){
        m_vk_worldgen.reset(); // finish only this submission before borrowed device is destroyed
        if(m_gpu_active && m_gpu_active->dispatched_vulkan){publish_gpu_batch(std::move(*m_gpu_active));m_gpu_active.reset();m_gpu_inflight.fetch_sub(1);}
    }
    m_vk_worldgen_runtime=runtime;
    // Legacy CPU chunk path still uses FP64 sample parity; the independently
    // verified GPU-only producer supports FP32 without changing old worlds.
    m_vk_worldgen_ready.store(runtime != nullptr);
}
#endif
void Chunk_Manager::set_vulkan_primary(bool enabled) {
    if (m_vulkan_primary == enabled) return;
    cancel_all_gpu_promotions();
    m_vulkan_primary = enabled;
    if (!enabled) prune_gpu_generation_claims(true);
    {std::lock_guard lock(m_job_mutex);m_vulkan_primary_worker.store(enabled, std::memory_order_relaxed);}
    m_job_available.notify_all();
    if (!enabled) {
        // GL meshes were deliberately not created while Vulkan was primary.
        // Mark every loaded chunk for the normal bounded GL rebuild scheduler.
        m_chunks.for_each([](const glm::ivec3&, const Chunk_Ptr& c){ c->mark_mesh_dirty(); });
        m_dirty_scan_clean = false;
    }
}

const std::vector<Renderable_Chunk>& Chunk_Manager::get_vulkan_resident_chunks() {
    // Raw resident list: do not depend on OpenGL meshing or camera frustum.
    // Include air chunks: they carry neighbour lighting and boundary state.
    if(m_vulkan_resident_epoch!=m_chunk_set_epoch){
        m_vulkan_resident_cache.clear();
        m_vulkan_resident_cache.reserve(m_chunks.size());
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk){
            m_vulkan_resident_cache.push_back({key,nullptr,chunk->get_mesh_version()});
        });
        m_vulkan_resident_epoch=m_chunk_set_epoch;
    }
    return m_vulkan_resident_cache;
}

std::vector<Renderable_Chunk> Chunk_Manager::get_renderable_chunks(
    const Frustum* frustum,
    const glm::vec3* camera_position,
    int flora_render_distance_chunks,
    bool spectator
) {
    OC_ZONE("ChunkMgr::get_renderable_chunks");
    (void)spectator;
    // CPU performs only a whole-chunk frustum test. GPU section/meshlet bounds belong to
    // the active COW generation and are more accurate; CPU-side section filtering based on
    // a newer not-yet-uploaded mesh can otherwise hide the previous complete generation.

    std::vector<Renderable_Chunk> result;
    result.reserve(m_loaded_cache.size() / 2 + 16);
    m_visible_chunks.clear();

    // Все загруженные чанки, в том числе пустые: через пустой воздух обзор идёт дальше, и без них
    // обход секций оборвался бы.
    if (m_loaded_cache_epoch != m_chunk_set_epoch || m_loaded_cache.size() != m_chunks.size()) {
        m_loaded_cache.clear();
        m_loaded_cache.reserve(m_chunks.size());
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
            m_loaded_cache.emplace_back(key, chunk.get());
        });
        m_loaded_cache_epoch = m_chunk_set_epoch;
    }
    const std::vector<std::pair<glm::ivec3, Chunk*>>& loaded = m_loaded_cache;
    struct Lod_Rebuild_Candidate {
        glm::ivec3 position{};
        int stride = 1;
        int priority = 0;
    };
    // LOD больше не ждёт полного завершения стриминга. При быстром полёте как раз
    // важно начинать упрощать уже видимую область, пока новые дальние колонки ещё строятся.
    const float player_speed = glm::length(m_player_velocity);
    const size_t lod_rebuilds_per_frame = player_speed >= 32.0f ? 6u : 4u;
    std::vector<Lod_Rebuild_Candidate> lod_rebuild_candidates;
    // Keep only the nearest few transitions in this bounded list: materializing a vector
    // of every out-of-date chunk on a 20-chunk world would itself create per-frame CPU work.
    lod_rebuild_candidates.reserve(lod_rebuilds_per_frame);
    const auto lod_candidate_less = [](const Lod_Rebuild_Candidate& a, const Lod_Rebuild_Candidate& b) {
        if (a.priority != b.priority) return a.priority < b.priority;
        if (a.position.y != b.position.y) return a.position.y < b.position.y;
        if (a.position.z != b.position.z) return a.position.z < b.position.z;
        return a.position.x < b.position.x;
    };

    for (const auto& [key, chunk] : loaded) {
        const Chunk_Meshes& meshes = chunk->get_meshes();
        if (chunk->is_empty() && !meshes.gpu_upload_pending) continue;
        // Захват области рисует только чанки плана (обычные чанки вокруг игрока, лежащие
        // вне плана, — глубокое подземелье/небо — в кадр не попадают).
        if (capture_active() && !capture_plan_contains(key)) continue;

        Renderable_Chunk renderable{key, &meshes, chunk->get_mesh_version()};
        bool has_any_geometry = false;
        for (size_t section_index = 0; section_index < meshes.sections.size(); ++section_index) {
            const Chunk_Section_Range& section = meshes.sections[section_index];
            if (!section.has_geometry) continue;
            renderable.section_visible[section_index] = true; // informational only; GPU tests real bounds
            has_any_geometry = true;
        }
        // Preserve the chunk in the frame list while a just-edited empty snapshot is pending:
        // Renderer can continue drawing its old active generation until the GPU fence commits.
        if (!has_any_geometry && !meshes.gpu_upload_pending) continue;

        const glm::vec3 chunk_min(
            static_cast<float>(key.x * Config::chunk_size) - 0.12f,
            static_cast<float>(key.y * Config::chunk_height) - 0.12f,
            static_cast<float>(key.z * Config::chunk_size) - 0.12f);
        const glm::vec3 chunk_max(
            chunk_min.x + static_cast<float>(Config::chunk_size) + 0.24f,
            static_cast<float>(key.y * Config::chunk_height + Config::chunk_height) + 0.12f,
            chunk_min.z + static_cast<float>(Config::chunk_size) + 0.24f);
        if (frustum && !frustum->intersects_aabb(chunk_min, chunk_max)) continue;

        const int wanted_lod = desired_lod_stride(key.x, key.y, key.z, meshes.lod_stride);
        if (wanted_lod != meshes.lod_stride &&
            !m_pending_mesh_rebuilds.contains(key.x, key.y, key.z)) {
            const Lod_Rebuild_Candidate candidate{
                key, wanted_lod, mesh_job_priority(key, false, true)};
            const auto insert_at = std::lower_bound(lod_rebuild_candidates.begin(),
                lod_rebuild_candidates.end(), candidate, lod_candidate_less);
            if (lod_rebuild_candidates.size() < lod_rebuilds_per_frame) {
                lod_rebuild_candidates.insert(insert_at, candidate);
            } else if (insert_at != lod_rebuild_candidates.end()) {
                lod_rebuild_candidates.insert(insert_at, candidate);
                lod_rebuild_candidates.pop_back();
            }
        }

        if (camera_position && flora_render_distance_chunks >= 0) {
            const int camera_chunk_x = static_cast<int>(
                std::floor(camera_position->x / static_cast<float>(Config::chunk_size)));
            const int camera_chunk_z = static_cast<int>(
                std::floor(camera_position->z / static_cast<float>(Config::chunk_size)));
            const int chunk_dx = std::abs(key.x - camera_chunk_x);
            const int chunk_dz = std::abs(key.z - camera_chunk_z);
            renderable.flora_skip_render =
                chunk_dx > flora_render_distance_chunks || chunk_dz > flora_render_distance_chunks;
        }

        result.push_back(renderable);
        m_visible_chunks.insert(key.x, key.y, key.z);
    }

    // Ограниченный поток LOD не создаёт массовый ремешинг за один кадр. Старый меш
    // остаётся на GPU до готовности нового; очередь результатов тоже приоритетная.
    for (const auto& candidate : lod_rebuild_candidates) {
        enqueue_mesh_rebuild(candidate.position.x, candidate.position.y, candidate.position.z,
                             false, candidate.stride);
    }

    return result;
}

// ============================================================================
//  Захват области (изометрический снимок)
// ============================================================================
bool Chunk_Manager::capture_plan_contains(const glm::ivec3& position) const {
    if (m_capture.top_cy.empty()) return false;
    const int dx = position.x - (m_capture.center_cx - m_capture.radius);
    const int dz = position.z - (m_capture.center_cz - m_capture.radius);
    if (dx < 0 || dz < 0 || dx >= m_capture.side || dz >= m_capture.side) return false;
    const size_t index = static_cast<size_t>(dz) * static_cast<size_t>(m_capture.side) + static_cast<size_t>(dx);
    return position.y >= m_capture.bottom_cy[index] && position.y <= m_capture.top_cy[index];
}

Chunk_Manager::Capture_Clip Chunk_Manager::current_capture_clip() const {
    Capture_Clip clip;
    if (capture_active()) {
        clip.active = true;
        clip.min_cx = m_capture.center_cx - m_capture.radius;
        clip.max_cx = m_capture.center_cx + m_capture.radius;
        clip.min_cz = m_capture.center_cz - m_capture.radius;
        clip.max_cz = m_capture.center_cz + m_capture.radius;
    }
    return clip;
}

void Chunk_Manager::begin_capture_region(int center_cx, int center_cz, int radius,
                                         int extra_depth_layers, int top_margin_blocks) {
    if (!m_world_generator) {
        LOG_ERROR("Chunk_Manager::begin_capture_region: World_Generator is not set");
        return;
    }
    // Capture requires the entire region on CPU; do not enter a load phase
    // that cannot finish while exclusive GPU sources remain.
    if (!m_gpu_chunk_claims.empty()) {
        LOG_ERROR("Capture region: retire GPU world claims first");
        return;
    }
    cancel_all_gpu_promotions();
    m_promotion_tracking_safe=false;
    m_capture = Capture_Region{};
    m_capture.phase = static_cast<int>(Capture_Phase::Planning);
    m_capture.center_cx = center_cx;
    m_capture.center_cz = center_cz;
    m_capture.radius = radius;
    m_capture.extra_depth = std::max(0, extra_depth_layers);
    m_capture.top_margin = std::max(0, top_margin_blocks);
    m_capture.side = 2 * radius + 1;
    m_capture.apron_side = m_capture.side + 2;
    const size_t apron_cells = static_cast<size_t>(m_capture.apron_side) * static_cast<size_t>(m_capture.apron_side);
    m_capture.col_min_h.assign(apron_cells, 0);
    m_capture.col_max_h.assign(apron_cells, 0);
    m_capture.planned_columns = 0;
    LOG_INFO("Capture region: planning " + std::to_string(m_capture.side) + "x" +
             std::to_string(m_capture.side) + " chunk columns");
}

void Chunk_Manager::capture_finish_planning() {
    const int side = m_capture.side;
    const int apron = m_capture.apron_side;
    const int min_cy = Config::world_min_chunk_y;
    const int max_cy = Config::world_max_chunk_y;
    constexpr int sea_level = World_Generator::sea_level();

    m_capture.bottom_cy.assign(static_cast<size_t>(side) * side, 0);
    m_capture.top_cy.assign(static_cast<size_t>(side) * side, 0);
    m_capture.chunks_total = 0;

    // Общий плоский низ среза (как «кусок земли» в Indev): самая низкая точка рельефа области.
    int global_lowest = std::numeric_limits<int>::max();
    for (int v : m_capture.col_min_h) global_lowest = std::min(global_lowest, v);
    const int flat_bottom = floor_div_chunk(global_lowest, Config::chunk_height) - m_capture.extra_depth;

    for (int z = 0; z < side; ++z) {
        for (int x = 0; x < side; ++x) {
            // Колонка (x,z) области лежит в (x+1, z+1) таблицы с кольцом.
            int lowest = std::numeric_limits<int>::max();
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const size_t a = static_cast<size_t>(z + 1 + dz) * apron + static_cast<size_t>(x + 1 + dx);
                    lowest = std::min(lowest, m_capture.col_min_h[a]);
                }
            }
            const size_t own = static_cast<size_t>(z + 1) * apron + static_cast<size_t>(x + 1);
            const int highest = std::max(m_capture.col_max_h[own], sea_level);

            // Верх — рельеф (или вода) плюс запас на деревья; низ — самая низкая точка этой
            // колонки и её соседей (иначе у обрыва у соседа были бы видны «дыры») плюс
            // дополнительные слои для толщины среза.
            int top = floor_div_chunk(highest + m_capture.top_margin, Config::chunk_height);
            int bottom = flat_bottom; (void)lowest;
            top = std::clamp(top, min_cy, max_cy);
            bottom = std::clamp(bottom, min_cy, top);

            const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
            m_capture.bottom_cy[index] = bottom;
            m_capture.top_cy[index] = top;
            m_capture.chunks_total += static_cast<size_t>(top - bottom + 1);
        }
    }

    if (std::getenv("OPTICRAFT_ISO_DEBUG")) {
        for (int z = 0; z < side; ++z) {
            std::string row;
            for (int x = 0; x < side; ++x) {
                const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
                row += "[" + std::to_string(m_capture.bottom_cy[index]) + ".." + std::to_string(m_capture.top_cy[index]) + "] ";
            }
            LOG_INFO("plan z=" + std::to_string(z) + ": " + row);
        }
    }

    // Ставим в очередь все чанки плана. Уже загруженные enqueue_chunk_load пропускает сам.
    const int origin_cx = m_capture.center_cx - m_capture.radius;
    const int origin_cz = m_capture.center_cz - m_capture.radius;
    for (int z = 0; z < side; ++z) {
        for (int x = 0; x < side; ++x) {
            const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
            const bool on_edge = x == 0 || z == 0 || x == side - 1 || z == side - 1;
            for (int cy = m_capture.bottom_cy[index]; cy <= m_capture.top_cy[index]; ++cy) {
                const int cx = origin_cx + x;
                const int cz = origin_cz + z;
                if (is_chunk_loaded(cx, cy, cz)) {
                    // Меш такого чанка был построен без учёта границы кадра — пересобрать.
                    if (on_edge) {
                        if (Chunk* existing = get_chunk(cx, cy, cz)) existing->mark_mesh_dirty();
                    }
                } else {
                    enqueue_chunk_load(cx, cy, cz);
                }
            }
        }
    }

    m_capture.phase = static_cast<int>(Capture_Phase::Generating);
    LOG_INFO("Capture region: " + std::to_string(m_capture.chunks_total) + " chunks planned");
}

void Chunk_Manager::pump_capture_region() {
    if (!capture_active()) return;
    const Capture_Phase phase = static_cast<Capture_Phase>(m_capture.phase);

    if (phase == Capture_Phase::Planning) {
        // Высоты считаем частями по бюджету времени, чтобы окно не зависало: на колонку
        // приходится 25 запросов к генератору.
        const int apron = m_capture.apron_side;
        const size_t total = static_cast<size_t>(apron) * static_cast<size_t>(apron);
        const auto start = std::chrono::steady_clock::now();
        static constexpr int probes[5] = {0, 8, 16, 24, Config::chunk_size - 1};

        while (m_capture.planned_columns < total) {
            const size_t index = m_capture.planned_columns;
            const int ax = static_cast<int>(index % static_cast<size_t>(apron));
            const int az = static_cast<int>(index / static_cast<size_t>(apron));
            // Индекс таблицы с кольцом -> чанковая колонка: ax=0 это колонка origin-1.
            const int cx = m_capture.center_cx - m_capture.radius - 1 + ax;
            const int cz = m_capture.center_cz - m_capture.radius - 1 + az;

            int lo = std::numeric_limits<int>::max();
            int hi = std::numeric_limits<int>::min();
            for (const int pz : probes) {
                for (const int px : probes) {
                    const int h = m_world_generator->get_height(cx * Config::chunk_size + px,
                                                                cz * Config::chunk_size + pz);
                    lo = std::min(lo, h);
                    hi = std::max(hi, h);
                }
            }
            m_capture.col_min_h[index] = lo;
            m_capture.col_max_h[index] = hi;
            ++m_capture.planned_columns;

            const double elapsed_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            if (elapsed_ms > capture_plan_budget_ms) break;
        }
        if (m_capture.planned_columns >= total) capture_finish_planning();
        return;
    }

    if (phase == Capture_Phase::Generating) {
        collect_finished_chunks();
        size_t loaded = 0;
        const int side = m_capture.side;
        const int origin_cx = m_capture.center_cx - m_capture.radius;
        const int origin_cz = m_capture.center_cz - m_capture.radius;
        for (int z = 0; z < side; ++z) {
            for (int x = 0; x < side; ++x) {
                const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
                for (int cy = m_capture.bottom_cy[index]; cy <= m_capture.top_cy[index]; ++cy) {
                    if (is_chunk_loaded(origin_cx + x, cy, origin_cz + z)) ++loaded;
                }
            }
        }
        if (loaded >= m_capture.chunks_total) {
            m_capture.lighting_columns_total = m_columns_pending_sky_recompute.size();
            m_capture.phase = static_cast<int>(Capture_Phase::Lighting);
        }
        return;
    }

    if (phase == Capture_Phase::Lighting) {
        // Небесный свет — пачками по колонкам; каждая пачка помечает затронутые меши грязными.
        std::unordered_set<uint64_t> batch;
        for (auto it = m_columns_pending_sky_recompute.begin();
             it != m_columns_pending_sky_recompute.end() && batch.size() < capture_sky_columns_per_frame;) {
            const uint64_t key = *it;
            batch.insert(key);
            it = m_columns_pending_sky_recompute.erase(it);
        }
        recompute_sky_lighting(batch);

        if (m_columns_pending_sky_recompute.empty()) {
            relight_block_light_new_chunks();
            // Меши строятся один раз, после того как весь свет посчитан.
            size_t dirty = 0;
            m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
                if (chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
            });
            m_capture.dirty_at_meshing_start = std::max<size_t>(dirty, 1);
            m_capture.phase = static_cast<int>(Capture_Phase::Meshing);
        }
        return;
    }

    if (phase == Capture_Phase::Meshing) {
        collect_finished_mesh_jobs();
        rebuild_dirty_chunks();

        size_t dirty = 0;
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
            if (chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
        });
        if (dirty == 0 && m_pending_mesh_rebuilds.empty() && m_mesh_rebuild_requeue.empty()) {
            if (!m_capture.remesh_pass_done) {
                // Второй проход: все меши плана пересобираются уже с окончательным светом
                // (ранние пересборки соседей могли застать неподсчитанный свет).
                m_capture.remesh_pass_done = true;
                m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
                    if (capture_plan_contains(key)) chunk->mark_mesh_dirty();
                });
                m_capture.dirty_at_meshing_start = std::max<size_t>(m_capture.chunks_total, 1);
                return;
            }
            m_capture.phase = static_cast<int>(Capture_Phase::Ready);
            LOG_INFO("Capture region: ready");
        }
        return;
    }
}

Chunk_Manager::Capture_Status Chunk_Manager::get_capture_status() const {
    Capture_Status status;
    status.phase = static_cast<Capture_Phase>(m_capture.phase);
    status.chunks_total = m_capture.chunks_total;
    if (!capture_active()) return status;

    switch (status.phase) {
        case Capture_Phase::Planning: {
            const double total = static_cast<double>(m_capture.apron_side) * m_capture.apron_side;
            status.progress = 0.05f * static_cast<float>(static_cast<double>(m_capture.planned_columns) / total);
            break;
        }
        case Capture_Phase::Generating: {
            // Считаем загруженные чанки плана (дёшево: по колонкам области).
            size_t loaded = 0;
            const int side = m_capture.side;
            const int origin_cx = m_capture.center_cx - m_capture.radius;
            const int origin_cz = m_capture.center_cz - m_capture.radius;
            for (int z = 0; z < side; ++z) {
                for (int x = 0; x < side; ++x) {
                    const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
                    for (int cy = m_capture.bottom_cy[index]; cy <= m_capture.top_cy[index]; ++cy) {
                        if (is_chunk_loaded(origin_cx + x, cy, origin_cz + z)) ++loaded;
                    }
                }
            }
            status.chunks_loaded = loaded;
            const float fraction = m_capture.chunks_total
                ? static_cast<float>(loaded) / static_cast<float>(m_capture.chunks_total) : 1.0f;
            status.progress = 0.05f + 0.60f * fraction;
            break;
        }
        case Capture_Phase::Lighting: {
            const float total = static_cast<float>(std::max<size_t>(m_capture.lighting_columns_total, 1));
            const float left = static_cast<float>(m_columns_pending_sky_recompute.size());
            status.chunks_loaded = m_capture.chunks_total;
            status.progress = 0.65f + 0.05f * std::clamp(1.0f - left / total, 0.0f, 1.0f);
            break;
        }
        case Capture_Phase::Meshing: {
            size_t dirty = 0;
            m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
                if (chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
            });
            status.chunks_loaded = m_capture.chunks_total;
            const float fraction = 1.0f - static_cast<float>(dirty) /
                                          static_cast<float>(m_capture.dirty_at_meshing_start);
            status.progress = 0.70f + 0.30f * std::clamp(fraction, 0.0f, 1.0f);
            break;
        }
        case Capture_Phase::Ready:
            status.chunks_loaded = m_capture.chunks_total;
            status.progress = 1.0f;
            break;
        case Capture_Phase::Inactive:
            break;
    }
    return status;
}

void Chunk_Manager::end_capture_region() {
    if (!capture_active()) return;

    const Capture_Clip clip = current_capture_clip();
    m_capture = Capture_Region{};

    // Не начатые задачи генерации области больше не нужны; уже идущие дойдут и будут
    // отброшены is_chunk_wanted, если лежат вне обычного окна вокруг игрока.
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        m_pending_jobs.clear();
        m_pending_region_prep_jobs.clear();
        m_pending_job_count.store(0);
        m_region_waiting_columns.clear();
        m_regions_preparing.clear();
        m_region_prep_queued_mask.clear();
    }
    m_requested_chunks.clear();

    // Меши, собранные во время захвата, построены с only_positive_faces (клип активен): у них нет
    // граней -X/-Y/-Z, а у граничных чанков ещё и боковые грани обрезаны воздухом. Пересобираем
    // все загруженные чанки; старый меш остаётся видимым до готовности нового, так что дыр не будет.
    // Задачи, которые ещё летели с клипом, при этом получат dirty-эпоху и поставятся заново.
    if (clip.active) {
        m_chunks.for_each([&](const glm::ivec3&, const Chunk_Ptr& chunk) {
            chunk->mark_mesh_dirty();
        });
    }

    // Следующий update_player_position пересчитает и загрузку, и выгрузку под обычное окно:
    // всё, что лежит вне него (срез мира), освободится.
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
    LOG_INFO("Capture region: closed");
}

std::vector<glm::ivec3> Chunk_Manager::take_unloaded_chunk_positions() {
    std::vector<glm::ivec3> unloaded;
    unloaded.swap(m_unloaded_since_last_query);
    return unloaded;
}

// Frame-local visual point lights. This lookup is intentionally read-only and
// does not mutate the block-light BFS or mesh rebuild queues.
std::vector<Chunk_Manager::Visual_Block_Light> Chunk_Manager::collect_visual_block_lights(
        const glm::vec3& eye,size_t max_lights) const {
    struct Candidate { Visual_Block_Light light;float score; };
    std::vector<Candidate> nearest;
    max_lights=std::min<size_t>(max_lights,16);
    if(!max_lights)return {};
    nearest.reserve(max_lights);
    const auto& registry=Block_Registry::get_instance();
    const uint8_t* emissions=registry.light_emission_table();
    constexpr int search=32;
    constexpr float maxDistanceSquared=40.f*40.f;
    const int baseX=int(std::floor(eye.x)),baseY=int(std::floor(eye.y)),baseZ=int(std::floor(eye.z));
    for(int cy=floor_div_chunk(baseY-search,Config::chunk_height);
        cy<=floor_div_chunk(baseY+search,Config::chunk_height);++cy)
        for(int cz=floor_div_chunk(baseZ-search,Config::chunk_size);
            cz<=floor_div_chunk(baseZ+search,Config::chunk_size);++cz)
            for(int cx=floor_div_chunk(baseX-search,Config::chunk_size);
                cx<=floor_div_chunk(baseX+search,Config::chunk_size);++cx){
                auto it=m_light_sources.find({cx,cy,cz});
                if(it==m_light_sources.end())continue;
                const Chunk* chunk=get_chunk(cx,cy,cz);
                if(!chunk)continue;
                const auto& indices=it->second;
                // Lakes of lava can contain tens of thousands of emitters in
                // one chunk: sample a deterministic bounded subset instead.
                const size_t stride=std::max<size_t>(1,(indices.size()+255)/256);
                for(size_t j=0;j<indices.size();j+=stride){
                    const glm::ivec3 local=light_source_local(indices[j]);
                    const glm::vec3 p{float(cx*Config::chunk_size+local.x)+0.5f,
                        float(cy*Config::chunk_height+local.y)+0.5f,
                        float(cz*Config::chunk_size+local.z)+0.5f};
                    const glm::vec3 delta=p-eye;
                    const float d2=glm::dot(delta,delta);
                    if(d2>maxDistanceSquared)continue;
                    const Block_ID id=static_cast<Block_ID>(chunk->get_block(local.x,local.y,local.z));
                    const float level=float(emissions[id]);
                    if(level<=0.f)continue;
                    const auto type=static_cast<Block_Types>(id);
                    glm::vec3 tint{1.f,0.82f,0.60f};
                    if(type==Block_Types::Torch)tint={1.f,0.66f,0.34f};
                    else if(type==Block_Types::Sun_Stone)tint={1.f,0.95f,0.78f};
                    else if(type==Block_Types::Lava)tint={1.f,0.43f,0.18f};
                    const float radius=std::clamp(level*0.90f+2.0f,4.0f,15.0f);
                    const float strength=std::clamp(level/14.f,0.20f,1.f);
                    const float score=strength/(1.f+0.035f*d2);
                    if(nearest.size()==max_lights && score<=nearest.back().score)continue;
                    Visual_Block_Light light{{p.x,p.y,p.z,radius},
                        {tint.x,tint.y,tint.z,strength}};
                    const auto pos=std::lower_bound(nearest.begin(),nearest.end(),score,
                        [](const Candidate& a,float v){return a.score>v;});
                    nearest.insert(pos,{light,score});
                    if(nearest.size()>max_lights)nearest.pop_back();
                }
            }
    std::vector<Visual_Block_Light> output;
    output.reserve(nearest.size());
    for(const auto& candidate:nearest)output.push_back(candidate.light);
    return output;
}
