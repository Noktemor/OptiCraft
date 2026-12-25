#include "utils/configs/Config_Player.h"
#include "world/crafting/Leaf_Decay.h"
#include "world/logic/Hopper_Intake.h"
#include "world/crafting/Double_Flower.h"
#include "world/blocks/Ladder_Mount.h"
#include "world/crafting/Plant_Harvest.h"
#include "world/decoration/Precipitation_Climate.h"
#include "world/decoration/Cold_Melt.h"
#include "world/chunks/Far_Horizon_Distant_Mask.h"
#include "world/chunks/Orgasm_Far_Voxel.h"
#include "world/chunks/Orgasm_Far_Saved_Producer.h"
#include "world/chunks/Orgasm_Region_Forecast.h"
#include "rendering/vulkan/streaming/Visual_Chunk_Snapshot.h"
#include "utils/profiling/Mesh_Trace.h"
#include "utils/profiling/Save_Phase_Trace.h"
#include "utils/profiling/Orgasm_Memory_Trace.h"
#include "world/fluids/Waterlogged.h"
#include "world/fluids/Frost_Step.h"
#include "world/enchanting/Anvil_Wear.h"
#include "world/storage/Coffer_Payload.h"
#include "utils/concurrency/Thread_Startup.h"
#include "world/chunks/Orgasm_Host_Memory_Sampler.h"
#include "world/logic/Hopper_Unload.h"
#include "world/logic/Logic_Manager.h"
#include <bitset>
#include "world/blocks/Prepared_Chest_Publication.h"
#include "world/blocks/Chest_Visual.h"
#include "world/fluids/Sponge.h"
#include "world/blocks/Block_Entity_Admission.h"
//
// Created by noktemor on 28.03.2026.
//


#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_Chunk_Read.h"
#include "world/chunks/Orgasm_Region_Deadlines.h"
#include "world/chunks/Orgasm_Admission.h"
#include "world/chunks/Orgasm_Window.h"
#include "world/chunks/Orgasm_Surface_Lane.h"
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
#include "world/structures/Rift_Loot.h"
#include "world/structures/Rift_Pass_Cache.h"
#include "world/structures/End_City_Loot.h"
#include "world/structures/End_Ship.h"
#include "world/structures/Rift_Equipment_Rewards.h"
#include "world/structures/Beacon_Logic.h"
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
#include <cstdio>
#include <string_view>
#include <span>
#include <algorithm>
#include <chrono>
#include <exception>
#include <stdexcept>
#include <stdexcept>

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



}

namespace { std::atomic<uint64_t> next_chunk_lookup_identity{1}; }

#if defined(__linux__)
static Host_Memory_Sampler::Sample read_host_memory() {
    // Host reclaimable RAM constrained by the visible cgroup2 hierarchy.
    linux_resource_limits::Memory_Sample sample;
    if (auto* f = std::fopen("/proc/meminfo", "r")) {
        char line[256]; unsigned long long total = 0, available = 0, value = 0;
        bool have_total = false, have_available = false;
        while (std::fgets(line, sizeof(line), f)) {
            if (std::sscanf(line, "MemTotal: %llu kB", &value) == 1) { total = value; have_total = true; }
            if (std::sscanf(line, "MemAvailable: %llu kB", &value) == 1) { available = value; have_available = true; }
            if (have_total && have_available) break;
        }
        std::fclose(f);
        if (have_total && have_available && total <= UINT64_MAX / 1024 && available <= total)
            sample = {total * 1024, available * 1024};
    }
    try {
        sample = linux_resource_limits::constrain_memory(sample, linux_resource_limits::cgroup2_ancestors());
    } catch (...) { /* host estimate remains usable if the group cannot be read */ }
    return {sample.total,sample.available};
}
static Host_Memory_Sampler::Sample sample_and_trim_host_memory() {
#if defined(__GLIBC__)
#if __GLIBC_PREREQ(2,33)
    // This is called exclusively by the process-wide background sampler.
    // Never trim from the owner fallback: allocator arena locks can wait.
    static const bool trimEnabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_ALLOCATOR_TRIM");return !v||v[0]!='0';}();
    static auto next=std::chrono::steady_clock::time_point{};
    static int64_t lastTrimRss=-1;
    if(trimEnabled){
        const auto now=std::chrono::steady_clock::now();
        if(now>=next){
            next=now+std::chrono::seconds(16);
            const auto before=::mallinfo2();
            constexpr size_t threshold=128u*1024u*1024u;
            if(before.fordblks>=threshold&&before.fordblks>=before.arena/4){
                const bool trace=Mesh_Trace::on();
                const auto rssBefore=Orgasm_Trace::rss_bytes();
                constexpr int64_t growth=64ll*1024ll*1024ll;
                if(rssBefore>=0&&lastTrimRss>=0&&rssBefore<lastTrimRss+growth)return read_host_memory();
                const auto begin=std::chrono::steady_clock::now();
                const int reclaimed=::malloc_trim(0);
                const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now()-begin).count();
                lastTrimRss=Orgasm_Trace::rss_bytes();
                if(trace){
                    const auto after=::mallinfo2();
                    Mesh_Trace::event("org_allocator_trim",rssBefore,lastTrimRss,
                        before.fordblks,after.fordblks,elapsed,reclaimed);
                }
            }
        }
    }
#endif
#endif
    return read_host_memory();
}
static Host_Memory_Sampler* process_host_sampler() noexcept {
    // Host/cgroup state is process-wide, not world-specific. Keep one
    // periodic reader through dimension switches and manager replacement.
    static const auto lane=[]() -> std::unique_ptr<Host_Memory_Sampler> {
        const char* flag=std::getenv("OPTICRAFT_ORGASM_ASYNC_MEMORY");
        if(flag&&flag[0]=='0')return {};
        try{return std::make_unique<Host_Memory_Sampler>(sample_and_trim_host_memory);}
        catch(...){return {};}
    }();
    return lane.get();
}
#endif

Chunk_Manager::Chunk_Manager(int load_radius, bool allow_legacy_gpu_worldgen, bool graphics_owned_legacy_worldgen)
    : m_chunk_lookup_identity(next_chunk_lookup_identity.fetch_add(1, std::memory_order_relaxed)), m_load_radius(load_radius),
      m_legacy_gpu_worldgen_allowed(allow_legacy_gpu_worldgen || graphics_owned_legacy_worldgen),
      m_legacy_gpu_service(graphics_owned_legacy_worldgen)
{
    // Слотов хватает на максимальную прорисовку в полном вертикальном окне плюс запас на задачи в
    // полёте и выгрузки. Пул не растёт: при исчерпании загрузка просто откладывается.
    constexpr size_t kPoolHeadroom = 2048;
    const int radius = std::max(load_radius, Config::render_distance_max);
    const size_t side = static_cast<size_t>(2 * radius + 1);
    const size_t capacity = side * side * static_cast<size_t>(2 * (Config::vertical_render_max + 1) + 1) + kPoolHeadroom;
    m_chunk_pool = std::make_unique<Chunk_Slot_Pool>(capacity);
    m_chunk_io = std::make_unique<Chunk_IO>();
#if defined(__linux__)
    if(process_host_sampler()){
        // Bootstrap a small reservation until the first real headroom arrives.
        m_request_budget.observe_available(1ull<<30,256ull<<20);
    }
#endif

    // auto (default): adaptively switch off if GPU compute steals render time.
    // OPTICRAFT_GPU_WORLDGEN=off / force for A/B measurements.
    if (const char* mode = std::getenv("OPTICRAFT_GPU_WORLDGEN")) {
        const std::string setting(mode);
        m_gpu_disabled.store(setting == "off" || setting == "0");
        m_gpu_force = setting == "force" || setting == "1";
    }
    if (!m_legacy_gpu_worldgen_allowed) {
        // Explicit force must not override graphics ownership. The independent
        // graphics-owned far producer is deliberately not disabled here.
        m_gpu_disabled.store(true);
        m_gpu_force = false;
    }
    m_gpu_world_window_view.publish(gpu_world_window_owner());
    start_workers();
}

Chunk_Manager::~Chunk_Manager() {
    m_surface_lane.reset();
    drain_gpu_generation_stop(true);
    stop_workers();
    clear_gpu_worldgen();
    // Воркеры уже остановлены, поэтому m_chunks трогает только этот поток.
    save_all();
}

bool Chunk_Manager::save_all(std::shared_ptr<Checkpoint_Chunk_Overlay>* checkpoint_overlay,bool* checkpoint_busy) {
    if(checkpoint_busy)*checkpoint_busy=false;
    Save_Phase_Trace::Timer saveTrace("org_save_chunk_phase");
    collect_work_receipts(); // already durable dirty revisions need not be restaged
    if(!m_block_entity_snapshot_writable){
        LOG_ERROR("Chunk_Manager::save_all: existing container snapshot could not be loaded; refusing to overwrite or checkpoint");
        return false;
    }
    saveTrace.mark(1);
    constexpr auto unlimited=std::numeric_limits<size_t>::max();
    if (!resume_pair_edit(unlimited)) {
        if (!m_chunk_io->drain() || !resume_pair_edit(unlimited)) return false;
    }
    const bool registered = resume_chunk_arrival();
    saveTrace.mark(2,m_chunks.size(),registered);
    if(checkpoint_overlay&&registered){
        try{
            auto overlay=std::make_shared<Checkpoint_Chunk_Overlay>();
            const auto root=m_world_file.get_path().parent_path();
            const auto relative=m_world_file.get_region_path(m_generation_folder).lexically_relative(root);
            bool captured=m_chunk_io->capture_pending_checkpoint(root,*overlay,checkpoint_busy);
            if(checkpoint_busy&&*checkpoint_busy)return false;
            if(captured)m_chunks.for_each_until([&](const glm::ivec3&,const Chunk_Ptr& chunk){
                if(!chunk->needs_work_snapshot())return true;
                // A current live dirty revision supersedes its accepted
                // pending predecessor. Do not mark either working copy clean.
                captured=overlay->add(relative,{chunk->get_chunk_x(),chunk->get_chunk_y(),chunk->get_chunk_z()},
                                      chunk->get_blocks());
                return captured;
            });
            if(captured){
                saveTrace.mark(3,overlay->size(),1);
                saveTrace.mark(4,1); // no mandatory drain: immutable exact overlay
                saveTrace.mark(5,1); // region pin flushes the base under its lock
                snapshot_hopper_cooldowns();
                saveTrace.mark(6,m_block_entities.size());
                const bool saved=Block_Entity_Store::save(get_block_entities_path(),m_block_entities);
                saveTrace.mark(7,saved);
                if(!saved)return false;
                Mesh_Trace::event("org_save_chunk_overlay",overlay->size(),overlay->bytes());
                *checkpoint_overlay=std::move(overlay);
                return true;
            }
        }catch(const std::bad_alloc&){}
        // Bounded capture unavailable: preserve the original drain and retry
        // semantics. Nothing was consumed or marked durable.
    }
    bool accepted = true;
    std::vector<Chunk*> captured;
    m_chunks.for_each_until([this, &accepted, &captured](const glm::ivec3&, const Chunk_Ptr& chunk) {
        if (!chunk->needs_work_snapshot()) return true;
        if (!save_chunk_to_disk(*chunk,true)) {
            // Explicit save may wait for IO; ordinary edits/unload never do.
            if (!m_chunk_io->drain() || !save_chunk_to_disk(*chunk,true)) {
                accepted = false;
                return false;
            }
        }
        captured.push_back(chunk.get());
        return true;
    });
    saveTrace.mark(3,captured.size(),accepted);
    const bool written = m_chunk_io->drain();
    saveTrace.mark(4,written);
    const bool flushed = m_world_file.flush_chunks(m_generation_folder);
    saveTrace.mark(5,flushed);
    if (!accepted || !written || !flushed || !registered) {
        LOG_ERROR("Chunk_Manager::save_all: uncommitted chunks; world must remain loaded");
        return false;
    }
    // The working copy is durable even if a later checkpoint publication
    // fails. A retry copies the same bytes; future edits mark them dirty again.
    for(Chunk* chunk:captured)chunk->confirm_work_snapshot();
    snapshot_hopper_cooldowns();
    saveTrace.mark(6,m_block_entities.size());
    const bool saved=Block_Entity_Store::save(get_block_entities_path(), m_block_entities);
    saveTrace.mark(7,saved);
    return saved;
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
    if (!active) {
        const auto first = m_hoppers.lower_bound({x_begin, std::numeric_limits<int>::min(),
                                                 std::numeric_limits<int>::min()});
        const auto last = m_hoppers.lower_bound({x_end, std::numeric_limits<int>::min(),
                                                std::numeric_limits<int>::min()});
        Hopper_Unload::apply(first,last,m_hopper_paused_at,m_hopper_ready,m_hoppers_resident,
            m_hopper_step,[&](const auto& key) {
                return key[1]>=y_begin && key[1]<y_end && key[2]>=z_begin && key[2]<z_end;
            });
        return;
    }
    const Chunk* arrival = m_chunks.find(cx,cy,cz);
    assert(arrival); // internal registration, never use the public visibility gate here
    std::vector<Hopper_Schedule::Key> reloaded;
    auto it = m_hoppers.lower_bound({x_begin, std::numeric_limits<int>::min(),
                                    std::numeric_limits<int>::min()});
    while (it != m_hoppers.end() && (*it)[0] < x_end) {
        const auto key = *it++;
        if (key[1] < y_begin || key[1] >= y_end || key[2] < z_begin || key[2] >= z_end) continue;
        if (arrival && arrival->get_block(key[0]-x_begin,key[1]-y_begin,key[2]-z_begin) == Block_Types::Hopper)
            reloaded.push_back(key);
        else m_hoppers_resident.erase(key);
        auto deadline = m_hopper_ready.find(key);
        if (deadline == m_hopper_ready.end()) continue;
        if (auto paused = m_hopper_paused_at.find(key); paused != m_hopper_paused_at.end()) {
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
    m_far_saved_lane.reset(); // invalidate old saved draw token before rebinding/clearing storage
    clear_work_receipts();
    clear_deferred_interior();clear_exact_visual();clear_surface_previews();m_surface_verified_columns.clear();m_surface_refined_columns.clear();m_far_fluid_visual_holds={};
    cancel_all_gpu_promotions();
    if (m_promotion_storage_bound) m_promotion_tracking_safe=false;
    m_promotion_storage_bound=true;
    // Пресет генерации реально меняется (см. Game::switch_generation_type) — сохраняем
    // содержимое контейнеров ПРЕДЫДУЩЕГО пресета, прежде чем переключиться на новый набор,
    // иначе то, что игрок успел положить в сундук, молча терялось бы при возврате назад.
    if (m_block_entity_snapshot_writable && !m_generation_folder.empty() && m_generation_folder != generation_folder) {
        snapshot_hopper_cooldowns();
        Block_Entity_Store::save(get_block_entities_path(), m_block_entities);
    }

    m_world_file = world_file;
    m_generation_folder = generation_folder;
    // Legacy per-section saves are read/migrated only; the game never creates
    // new ones in the exclusive working world. Build its bounded index off-owner.
    m_legacy_index.bind(m_world_file.get_legacy_chunk_path(0,0,0,m_generation_folder).parent_path());
    m_legacy_plan_pending=true;
    m_deadline_latency.clear();
    m_arrival_timing={};
    m_arrival_liquid_masks.reset();
    m_arrival_source_masks.reset();
    m_arrival_lease={};
    // Загрузка индекса только при открытии/смене мира, не в игровом кадре.
    m_gpu_persistence_region=m_world_file.open_region(m_generation_folder);
    if (m_gpu_persistence_region)
        (void)m_gpu_persistence_region->prepare_index();

    m_processing_entities.clear();
    const auto container_path=get_block_entities_path();
    m_block_entity_snapshot_writable=true;
    if(!Block_Entity_Store::load(container_path,m_block_entities)){
        // The loader leaves its destination intact on error. It must not
        // remain active now that this manager is bound to another world.
        m_block_entities.clear();
        std::error_code error;
        const bool existing=std::filesystem::exists(container_path,error);
        m_block_entity_snapshot_writable=!existing&&!error;
        if(m_block_entity_snapshot_writable){
            // A dangling symbolic link names an existing snapshot path.
            const auto status=std::filesystem::symlink_status(container_path,error);
            m_block_entity_snapshot_writable=status.type()==std::filesystem::file_type::not_found&&
                (!error||error==std::errc::no_such_file_or_directory);
        }
        if(!m_block_entity_snapshot_writable)
            LOG_ERROR("Chunk_Manager::set_world_storage: existing container snapshot is unreadable; keeping it unchanged: "+
                      container_path.string());
    }
    for (auto& [pos, entity] : m_block_entities) index_processing_entity(pos, entity);
    restore_hopper_cooldowns();
}

std::filesystem::path Chunk_Manager::get_block_entities_path() const {
    std::filesystem::path dir = m_world_file.get_path();
    dir.remove_filename();
    return dir / ("block_entities_" + m_generation_folder + ".json");
}

Block_Entity* Chunk_Manager::get_block_entity(int wx, int wy, int wz) {
    if (m_chunk_arrival.pending() && m_chunk_arrival.contains(get_chunk_coords_for_world(wx,wy,wz))) return nullptr;
    const auto key=glm::ivec3{wx,wy,wz};
    if (const auto it=m_block_entities.find(key);it!=m_block_entities.end())return &it->second;
    // Генерация пишет блоки непосредственно в Chunk_Block_Grid. Не создаём
    // Block_Entity для каждого такого сундука при генерации: инициализируем
    // только подтверждённый сундук подземелья или шахты при первом обращении.
    if(!m_world_generator)return nullptr;
    const auto c=get_chunk_coords_for_world(wx,wy,wz);
    if(!is_chunk_loaded(c.x,c.y,c.z))return nullptr;
    const auto block=get_block_world(wx,wy,wz);
    // Structures write the block grid directly. Generated workstations
    // start empty and are admitted on first use, like placed workstations.
    if(block==Block_Types::Scribe_Shelf || block==Block_Types::Lectern || block==Block_Types::Alchemy_Station || Anvil_Wear::is_anvil(block)){
        if(!Block_Entity_Admission::insert(m_block_entities,m_processing_entities,m_hoppers,
                m_hoppers_resident,key,c,block_entity_type_for(block),true))return nullptr;
        return &m_block_entities.find(key)->second;
    }
    if(block!=Block_Types::Chest)return nullptr;
    // Placement order is dungeon -> mine -> temple. The most recently
    // generated structure takes precedence if rare site footprints overlap.
    const uint32_t rift=m_world_generator->rift_chest_kind(wx,wy,wz);
    const bool lower_well=!rift&&m_world_generator->rift_well_chest_at(wx,wy,wz);
    bool waystation=false;
    const bool nether=!rift && !lower_well && m_world_generator->nether_chest_at(wx,wy,wz,&waystation);
    const bool fortress=!rift && !lower_well && !nether && m_world_generator->fortress_chest_at(wx,wy,wz);
    bool survey=false,salvage=false;
    const bool ocean=!rift && !lower_well && !nether && !fortress && m_world_generator->ocean_chest_at(wx,wy,wz,&survey,&salvage);
    const auto temple=(!rift && !lower_well && !nether && !fortress && !ocean)
        ? m_world_generator->temple_chest_info(wx,wy,wz) : std::nullopt;
    const bool mine=!rift && !lower_well && !nether && !fortress && !ocean && !temple && m_world_generator->mine_chest_at(wx,wy,wz);
    const bool dungeon=!rift && !lower_well && !nether && !fortress && !ocean && !temple && !mine && m_world_generator->dungeon_chest_at(wx,wy,wz);
    const bool city=!rift && !lower_well && m_world_generator->end_city_chest_at(wx,wy,wz);
    const bool pass=!rift&&!lower_well&&!city&&m_world_generator->rift_pass_cache_at(wx,wy,wz);
    if(!dungeon && !mine && !temple && !ocean && !fortress && !nether && !rift && !lower_well && !city && !pass)return nullptr;
    // Fill a detached node before publishing it or changing a neighboring chest.
    // If allocation fails, propagate as before: treating an uninitialized chest as
    // absent could let destruction discard loot. A later access can retry.
    {
        Block_Entity_Map staged;
        auto chest=Block_Entity::make(Block_Entity_Type::Chest);
        if(rift)Rift_Loot::fill(chest,m_world_generator->get_seed(),wx,wz,rift);
        else if(lower_well){
            // Ordinary cache: assists the same portal, never substitutes a second one.
            chest.slots[4]={Block_Types::Eye_Of_Ender,1};
            chest.slots[10]={Block_Types::Torch,4};
            chest.slots[16]={Block_Types::Bread,1};
        }
        else if(city)End_City_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(pass)Rift_Pass_Cache::fill(chest);
        else if(nether){
            if(waystation)Nether_Loot::fill_waystation(chest,m_world_generator->get_seed(),wx,wy,wz);
            else Nether_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        }
        else if(fortress)Fortress_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        else if(ocean){
            if(salvage)Ocean_Loot::fill_salvage(chest);
            else if(survey)Ocean_Loot::fill_survey(chest,m_world_generator->get_seed(),wx,wy,wz);
            else Ocean_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        }
        else if(temple)Temple_Loot::fill_detected(chest,m_world_generator->get_seed(),wx,wy,wz,*temple);
        else if(mine)Mine_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        else Dungeon_Loot::fill(chest,m_world_generator->get_seed(),wx,wy,wz);
        // This detached chest exists only on first access to a generated
        // container. Initialized entries (including empty ones) have already
        // returned above; other dimensions and placed chests stay unchanged.
        if(m_rift_equipment_rewards&&m_world_generator->get_dimension_id()==Dimension_Id::End&&
           (city||rift==End_Ship::hold_kind))
            (void)Rift_Equipment_Rewards::temper(chest,m_world_generator->get_seed(),wx,wy,wz);
        staged.emplace(key,std::move(chest));
        if(!Prepared_Chest_Publication::prepare(m_block_entities,staged)) return nullptr;
        auto& entity = Prepared_Chest_Publication::publish(m_block_entities,staged,key);
        refresh_chest_visual_neighbors(key);
        return &entity;
    }
}

const Block_Entity* Chunk_Manager::get_block_entity(int wx, int wy, int wz) const {
    if (m_chunk_arrival.pending() && m_chunk_arrival.contains(get_chunk_coords_for_world(wx,wy,wz))) return nullptr;
    const auto it = m_block_entities.find(glm::ivec3{wx, wy, wz});
    return it == m_block_entities.end() ? nullptr : &it->second;
}

Block_Entity* Chunk_Manager::get_paired_block_entity(int wx, int wy, int wz) {
    Block_Entity* entity = get_block_entity(wx, wy, wz);
    if (!entity || !entity->has_pair()) return nullptr;
    return get_block_entity(wx + entity->paired_dx, wy, wz + entity->paired_dz);
}

void Chunk_Manager::refresh_chest_visual(glm::ivec3 pos) {
    const glm::ivec3 step{Config::chunk_size,Config::chunk_height,Config::chunk_size};
    const auto addr = [&](glm::ivec3 p) { return get_chunk_coords_for_world(p.x,p.y,p.z); };
    const auto c = addr(pos), l = pos - c * step;
    // Arrival can repair legacy/stale appearance before the first mesh is published.
    auto* chunk = m_chunks.find(c.x,c.y,c.z);
    if (!chunk) return;
    const auto chest_type=chunk->get_block(l.x,l.y,l.z);
    if(!shared_chest_block(chest_type))return;
    const uint8_t old = chunk->get_meta(l.x,l.y,l.z);
    uint8_t want = Chest_Visual::single(old);
    const auto it = m_block_entities.find(pos);
    if (it != m_block_entities.end() && shared_chest_entity(it->second.type)) {
        const int dx=it->second.paired_dx, dz=it->second.paired_dz;
        if (std::abs(dx)+std::abs(dz) == 1) {
            const auto q=pos+glm::ivec3(dx,0,dz), qc=addr(q), ql=q-qc*step;
            const auto other=m_block_entities.find(q);
            const auto* partner=m_chunks.find(qc.x,qc.y,qc.z);
            if (other!=m_block_entities.end() && other->second.type==it->second.type &&
                other->second.paired_dx==-dx && other->second.paired_dz==-dz &&
                (!partner || partner->get_block(ql.x,ql.y,ql.z)==chest_type)) {
                const bool second=dx<0 || dz<0;
                unsigned facing=Chest_Visual::single(old);
                if (second) facing=partner ? Chest_Visual::single(partner->get_meta(ql.x,ql.y,ql.z))
                                          : Chest_Visual::facing(old);
                want=Chest_Visual::pair(old,facing,dx!=0,second);
            }
        }
    }
    if (old == want) return;
    chunk->prepare_meta_write(l.x,l.y,l.z,want);
    // Enqueue before the non-allocating write: on a retry no invalidation is lost.
    if (m_chunk_arrival.visible(c)) request_urgent_mesh_rebuild(c.x,c.y,c.z);
    chunk->set_meta(l.x,l.y,l.z,want);
}

void Chunk_Manager::refresh_chest_visual_neighbors(glm::ivec3 pos) {
    refresh_chest_visual(pos);
    constexpr glm::ivec3 sides[]{{-1,0,0},{1,0,0},{0,0,-1},{0,0,1}};
    for (const auto& d:sides) refresh_chest_visual(pos+d);
}

void Chunk_Manager::index_processing_entity(const glm::ivec3& pos, Block_Entity& entity) {
    if (!indexed_block_entity(entity.type)) return;
    const auto chunk = get_chunk_coords_for_world(pos.x, pos.y, pos.z);
    m_processing_entities.insert({chunk.x, chunk.y, chunk.z}, {pos.x, pos.y, pos.z}, entity,
                                 is_chunk_loaded(chunk.x, chunk.y, chunk.z));
}

void Chunk_Manager::sync_block_entity(int wx, int wy, int wz, Block_Types old_type, Block_Types new_type) {
    const glm::ivec3 world_pos{wx, wy, wz};
    const Block_Entity_Type old_entity_type = block_entity_type_for(old_type);
    const Block_Entity_Type new_entity_type = block_entity_type_for(new_type);

    if (old_entity_type == new_entity_type) {
        return; // сняли и тут же поставили тот же тип контейнера (или вообще не менялось) — не трогаем содержимое
    }
    if (old_entity_type!=Block_Entity_Type::None && new_entity_type!=Block_Entity_Type::None)
        throw std::logic_error("replace a stateful block by removing it first");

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
        if (it != m_block_entities.end() && indexed_block_entity(it->second.type)) {
            const auto c = get_chunk_coords_for_world(wx, wy, wz);
            m_processing_entities.erase({c.x, c.y, c.z}, {wx, wy, wz});
        }
        m_block_entities.erase(world_pos);
        if(old_entity_type==Block_Entity_Type::Hopper){m_hoppers.erase({wx,wy,wz});m_hoppers_resident.erase({wx,wy,wz});m_hopper_ready.erase({wx,wy,wz});m_hopper_paused_at.erase({wx,wy,wz});}
    }

    if (new_entity_type != Block_Entity_Type::None) {
        const auto c=get_chunk_coords_for_world(wx,wy,wz);
        if (!Block_Entity_Admission::insert(m_block_entities,m_processing_entities,m_hoppers,
                m_hoppers_resident,world_pos,c,new_entity_type,is_chunk_loaded(c.x,c.y,c.z)))
            throw std::logic_error("conflicting block entity admission");
    }
}

void Chunk_Manager::tick_cold_melt(float dt,glm::ivec3 center){
    if(!std::isfinite(dt)||dt<=0.f||!m_world_generator)return;
    m_cold_melt_elapsed=std::min(.5f,m_cold_melt_elapsed+dt);
    if(m_cold_melt_elapsed<.5f||m_chunk_arrival.pending())return;
    m_cold_melt_elapsed=0.f;
    // Cold blocks are not active simulation entities. Bound the search to
    // one exact neighborhood section; no arrival or generation work.
    const unsigned i=(m_cold_melt_cursor+13u)%27u;
    m_cold_melt_cursor=(m_cold_melt_cursor+1u)%27u;
    const auto c=get_chunk_coords_for_world(center.x,center.y,center.z)+
        glm::ivec3(int(i%3u)-1,int(i/9u)-1,int((i/3u)%3u)-1);
    const auto* chunk=get_chunk(c.x,c.y,c.z);
    if(!chunk||!chunk->get_blocks().any_used_block([](Block_ID id){
        return Cold_Melt::candidate(static_cast<Block_Types>(id));
    }))return;
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    const glm::ivec3 origin=c*glm::ivec3(n,h,n);
    std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
    chunk->get_blocks().unpack(flat.data());
    const bool nether=m_world_generator->get_dimension_id()==Dimension_Id::Nether;
    unsigned edits=0;
    for(size_t k=0;k<flat.size()&&edits<8;++k){
        const auto b=static_cast<Block_Types>(flat[k]);
        if(!Cold_Melt::candidate(b))continue;
        const int x=int(k%n),y=int(k/(n*n)),z=int((k/n)%n);
        const auto p=origin+glm::ivec3(x,y,z);
        // Unsupported snow has no harvesting tool, hence no drop. Only
        // exact support is evidence: a missing section is not empty space.
        if(b==Snow_Layers::block&&p.y>Config::world_min_y){
            const auto floor=p-glm::ivec3(0,1,0);
            const auto fc=get_chunk_coords_for_world(floor.x,floor.y,floor.z);
            if(const auto* support=get_chunk(fc.x,fc.y,fc.z)){
                const auto local=floor-fc*glm::ivec3(n,h,n);
                if(!get_block_props(support->get_block(local.x,local.y,local.z)).is_solid){
                    if(set_plant_block_world(p,Block_Types::Air,0))++edits;
                    continue;
                }
            }
        }
        // A preceding edit can invalidate the light wave. Never use stale
        // high block light; physical support checking is independent.
        if(!block_light_stable_for_simulation())continue;
        const auto next=Cold_Melt::replacement(b,chunk->get_packed_light(x,y,z),nether);
        if(!next)continue;
        if(set_block_world(p.x,p.y,p.z,*next,0))++edits;
    }
}

void Chunk_Manager::update_fluids(float delta_time) {
    OC_ZONE("ChunkMgr::update_fluids");
    // Registration has already queued liquid cells. Do not consume them as
    // unloaded cells before publication, or lose the seed ticks permanently.
    if (m_chunk_arrival.pending()) return;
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
                m_fluid_save_pending.insert(key.x, key.y, key.z);
                m_fluid_save_queue.push_back(key);
                break; // retry next tick; do not spin on a full write pool
            }
        }
    }

    // No unbounded synchronous lighting recalculation inside a fluid tick.
    // Tile granularity deduplicates neighbouring updates from one lava front.
    m_light_system.drain_fluid_edits();
    OC_PLOT("Fluid save chunks pending", m_fluid_save_queue.size());
    OC_PLOT("Resident chunks", m_chunks.size());
    OC_PLOT("Chunk generation in-flight", m_requested_chunks.size());
    OC_PLOT("CPU mesh work outstanding", m_mesh_work_budget.outstanding());
    OC_PLOT("Emissive source chunks", m_light_system.source_chunk_count());
    OC_PLOT("Fluid pending cells", m_fluids.pending_count());
}

#include "world/crafting/Infusion.h"
#include "world/crafting/Furnace.h"
#include "world/logic/Hopper.h"
#include "world/blocks/Record_Player.h"
#include "world/logic/Hopper_Schedule.h"
#include "world/logic/Rift_Sensor_Sky.h"

void Chunk_Manager::ensure_hopper(glm::ivec3 p) {
    const auto c=get_chunk_coords_for_world(p.x,p.y,p.z);
    if(!is_chunk_loaded(c.x,c.y,c.z)||get_block_world(p.x,p.y,p.z)!=Block_Types::Hopper)return;
    if(!get_block_entity(p.x,p.y,p.z))sync_block_entity(p.x,p.y,p.z,Block_Types::Air,Block_Types::Hopper);
}

void Chunk_Manager::update_hoppers(const std::function<bool(glm::ivec3)>& powered,
                                  const std::function<bool(glm::ivec3,Block_Entity&)>& collect,
                                  const Hopper_Composter& composter,
                                  const std::function<void(glm::ivec3)>& container_changed,
                                  const std::function<bool(glm::ivec3,Block_Entity&)>& push_mobile) {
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
        if(!shared_chest_entity(e.type)||!e.has_pair())return nullptr;
        auto* other=entity_at(p+glm::ivec3(e.paired_dx,0,e.paired_dz));
        return other&&other->type==e.type&&other->paired_dx==-e.paired_dx&&other->paired_dz==-e.paired_dz?other:nullptr;
    };
    const auto chest_pair_order=[&](glm::ivec3 p,Block_Entity& e){
        auto* partner=paired(p,e);
        auto* first=&e;
        if(partner){
            const auto q=p+glm::ivec3(e.paired_dx,0,e.paired_dz);
            if(Hopper::paired_partner_first(get_block_meta_world(p.x,p.y,p.z),
                                           get_block_meta_world(q.x,q.y,q.z),e.paired_dx,e.paired_dz))
                std::swap(first,partner);
        }
        return std::pair{first,partner};
    };
    const auto shelf_mask=[](const Block_Entity& e){
        return e.type==Block_Entity_Type::Scribe_Shelf?Book_Shelf::occupied(e):0u;
    };
    const auto notify_container=[&](glm::ivec3 p,Block_Entity& e,unsigned before){
        if(e.type==Block_Entity_Type::Scribe_Shelf){
            const auto changed=before^shelf_mask(e);
            for(unsigned i=0;i<6;++i)if(changed&(1u<<i)){
                const auto old=get_block_meta_world(p.x,p.y,p.z);
                set_block_meta_world(p.x,p.y,p.z,Book_Shelf::changed(old,i));break;
            }
            return;
        }
        if(!container_changed)return;
        // The logic manager filters by the live inventory block type.
        container_changed(p);
        if(paired(p,e))container_changed(p+glm::ivec3(e.paired_dx,0,e.paired_dz));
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
        try {
            Hopper_Schedule::Deadline_Admission sender(m_hopper_ready,k);
            const auto d=Hopper::offset(get_block_meta_world(p.x,p.y,p.z));
            const auto target=p+d,above=p+glm::ivec3(0,1,0);
            bool transferred=false;
            const auto commit_sender=[&]() noexcept {
                transferred=true;
                sender.commit(m_hopper_step+Hopper_Cooldown::transfer_ticks);
            };
            if(auto* dst=entity_at(target)){
                const auto before=shelf_mask(*dst);
                bool moved=false;
                const bool empty=std::all_of(dst->slots.begin(),dst->slots.end(),[](const auto& s){return s.is_empty();});
                if(empty&&dst->type==Block_Entity_Type::Hopper){
                    const Hopper_Schedule::Key receiver{target.x,target.y,target.z};
                    Hopper_Schedule::Deadline_Admission receive(m_hopper_ready,receiver);
                    moved=Hopper::push(*h,*dst,d.y==-1,recipes);
                    if(moved){
                        commit_sender();
                        receive.commit(m_hopper_step+Hopper_Schedule::empty_receiver_delay(
                            m_hoppers_resident,receiver,m_hopper_step));
                    }
                }else{
                    const auto [first,other]=chest_pair_order(target,*dst);
                    moved=other?Hopper::push_paired_chest(*h,*first,*other)
                               :Hopper::push(*h,*first,d.y==-1,recipes);
                    if(moved)commit_sender();
                }
                if(moved)notify_container(target,*dst,before);
            }else if(d.y==-1&&composter.feed&&
                     std::ranges::any_of(h->slots,[](const auto& slot){return !slot.is_empty();})&&
                     loaded(target)&&get_block_world(target.x,target.y,target.z)==Block_Types::Composter){
                if(composter.feed(target,*h))commit_sender();
            }else if(push_mobile&&loaded(target)&&
                     std::ranges::any_of(h->slots,[](const auto& slot){return !slot.is_empty();})){
                if(push_mobile(target,*h))commit_sender();
            }
            if(auto* src=entity_at(above)){
                const auto before=shelf_mask(*src);
                const auto [first,other]=chest_pair_order(above,*src);
                bool pulled=Hopper::pull(*first,*h);
                if(!pulled&&other)pulled=Hopper::pull(*other,*h);
                if(pulled){commit_sender();notify_container(above,*src,before);}
            }else if((composter.collect||collect)&&loaded(above)){
                const auto above_type=get_block_world(above.x,above.y,above.z);
                if(composter.collect&&above_type==Block_Types::Composter){
                    if(composter.collect(above,*h))commit_sender();
                }else if(collect&&Hopper_Intake::upper_open(above_type)){
                    if(collect(p,*h))commit_sender();
                }
            }
            // Sample after push and pull so a balanced transfer cannot
            // expose a fictitious empty slot for a whole game tick.
            if(transferred&&container_changed)container_changed(p);
        } catch(const std::bad_alloc&) {
            // No transfer without its deadline; a successful push remains
            // cooling even if a subsequent pull/collection could not allocate.
        }
    });
}


int Chunk_Manager::expedition_beacon_level(glm::ivec3 p) {
    if(!m_world_generator || !m_world_generator->get_dimension().has_sky_light||
       p.y<Config::world_min_y+1||p.y>Config::world_max_y)return 0;
    const auto resident=[&](glm::ivec3 at){
        const auto ch=get_chunk_coords_for_world(at.x,at.y,at.z);
        return is_chunk_loaded(ch.x,ch.y,ch.z);
    };
    if(!resident(p)||get_block_world(p.x,p.y,p.z)!=Beacon_Logic::block||m_light_system.sunlight_height_at(p.x,p.z)>p.y)return 0;
    return Beacon_Logic::layers([&](int x,int y,int z){
        const glm::ivec3 at=p+glm::ivec3(x,y,z);
        if(at.y<Config::world_min_y||!resident(at))return Block_Types::Air;
        return get_block_world(at.x,at.y,at.z);
    });
}

void Chunk_Manager::nearby_expedition_beacons(glm::vec3 player,std::vector<Beacon_Pulse>& pulses) {
    pulses.clear();
    if(!m_processing_entities.active_count()||!m_world_generator||
       !m_world_generator->get_dimension().has_sky_light)return;
    constexpr int r=Beacon_Logic::max_range;
    const glm::ivec3 cell(glm::floor(player));
    const auto lo=get_chunk_coords_for_world(cell.x-r,Config::world_min_y,cell.z-r);
    const auto hi=get_chunk_coords_for_world(cell.x+r,std::min(Config::world_max_y,cell.y+r),cell.z+r);
    for(int z=lo.z;z<=hi.z;++z)for(int y=lo.y;y<=hi.y;++y)for(int x=lo.x;x<=hi.x;++x)
        m_processing_entities.visit_chunk({x,y,z},[&](const auto& key,const Block_Entity& e){
            if(e.type!=Block_Entity_Type::Expedition_Beacon)return;
            const glm::ivec3 pos{key[0],key[1],key[2]};
            if(!Beacon_Logic::in_range(player,pos,Beacon_Logic::layer_count))return;
            const int tier=expedition_beacon_level(pos);
            if(tier>0){
                const auto meta=get_block_meta_world(pos.x,pos.y,pos.z);
                pulses.push_back({pos,uint8_t(tier),Beacon_Logic::selected_power(meta,tier),Beacon_Logic::upgraded(meta,tier),Beacon_Logic::regeneration(meta,tier)});
            }
        });
}

Block_Entity* Chunk_Manager::record_playlist_chest(glm::ivec3 record) {
    if(record.y>=Config::world_max_y)return nullptr;
    const auto p=record+glm::ivec3{0,1,0};
    const auto c=get_chunk_coords_for_world(p.x,p.y,p.z);
    if(!is_chunk_loaded(c.x,c.y,c.z)||!shared_chest_block(get_block_world(p.x,p.y,p.z)))return nullptr;
    auto* chest=get_block_entity(p.x,p.y,p.z);
    return chest&&Record_Player::playlist_chest(*chest)?chest:nullptr;
}

void Chunk_Manager::update_block_entities(float delta_time,Furnace_Audio_Batch* audio,
                                         const Entity_Signal_Change& signal_change,const Brew_Commit& brewed,const Spawner_Tick& spawn) {
    auto emit=[&](glm::ivec3 pos,bool completed){if(!audio||audio->count>=audio->events.size())return;auto d=glm::vec3(pos)+glm::vec3(.5f)-audio->listener;if(glm::dot(d,d)<=48.f*48.f)audio->events[audio->count++]={pos,completed};};
    OC_ZONE("ChunkMgr::update_block_entities");
    const Smelting_Registry& smelting = Smelting_Registry::get_instance();
    OC_PLOT("Resident processing block entities", m_processing_entities.active_count());
    m_processing_entities.visit([&](const auto& key, Block_Entity& entity) {
        const glm::ivec3 pos{key[0], key[1], key[2]};
        if (m_chunk_arrival.pending() && m_chunk_arrival.contains(get_chunk_coords_for_world(pos.x,pos.y,pos.z))) return;
        if(entity.type==Block_Entity_Type::Mob_Spawner){
            if(spawn&&get_block_world(pos.x,pos.y,pos.z)==Block_Types::Dungeon_Spawner)spawn(pos,entity);
            return;
        }
        if(entity.type==Block_Entity_Type::Record_Player){
            const int before=Record_Player::comparator_output(entity);
            // Most ticks only decrement playback; look up the chest when a
            // transition can actually happen.
            const auto result=Record_Player::tick_playlist(entity,entity.record_ticks_left<=1
                ? record_playlist_chest(pos):nullptr);
            const bool playing=Record_Player::playing(entity);
            const auto old=get_block_meta_world(pos.x,pos.y,pos.z);
            const bool filled=Record_Player::comparator_output(entity)>0;
            const auto next=uint8_t((old&~(Record_Player::playing_bit|Record_Player::filled_bit))|
                (filled?Record_Player::filled_bit:0u)|(playing?Record_Player::playing_bit:0u));
            if(old!=next)set_block_meta_world(pos.x,pos.y,pos.z,next);
            if(signal_change){
                if(before!=Record_Player::comparator_output(entity))signal_change(pos);
                if(result.swapped)signal_change(pos+glm::ivec3{0,1,0});
            }
            if(playing&&(result.started||!(old&Record_Player::playing_bit))&&audio&&audio->count<audio->events.size()){
                const auto d=glm::vec3(pos)+glm::vec3(.5f)-audio->listener;
                if(glm::dot(d,d)<=32.f*32.f)
                    audio->events[audio->count++]={pos,false,Record_Player::track(entity.slots[0].type),result.started};
            }
            return;
        }
        if(entity.type==Block_Entity_Type::Infusion_Station){
            const bool brewing=entity.brew_reagent!=Block_Types::Air;
            if(Infusion::tick(entity,delta_time)){
                emit(pos,true);
                if(brewing&&brewed)brewed(pos);
                if(brewing&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Brewing] Batch complete, charges="+std::to_string(entity.brew_charges));
            }
            return;
        }
        if (entity.type != Block_Entity_Type::Furnace || entity.slots.size() != Block_Entity_Slots::furnace) return;
        const auto events = Furnace::tick(entity, delta_time, smelting);
        if (events.ignited) emit(pos, false);
        if (events.completed) emit(pos, true);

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
    });
}

void Chunk_Manager::start_workers() {
    // Shared CPU capacity estimate for the two frame/tick pools and streaming.
    // Preserve at least one general and one mesh worker even on small systems.
    const unsigned int worker_count = chunk_pool_workers(available_cpu_threads());

    m_workers.reserve(worker_count);
    start_threads_transactionally([&] {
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
    }, [this] { stop_workers(); });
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

bool Chunk_Manager::requeue_generation(const Chunk_Job& job) {
    Chunk_Column_Job column;
    column.chunk_x = job.position.x;
    column.chunk_z = job.position.z;
    column.generation_id = job.generation_id;
    column.priority = job.priority;
    column.chunks.push_back(job);
    return enqueue_generation_column(std::move(column));
}

static bool vertical_region_gate_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_VERTICAL_REGION_GATE");return !v||v[0]!='0';}();
    return enabled;
}
static bool vertical_region_forecast_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_VERTICAL_REGION_FORECAST");return !v||v[0]!='0';}();
    return enabled&&vertical_region_gate_enabled();
}
static bool arrival_provenance_enabled()noexcept{
    static const bool enabled=[]{
        const char* value=std::getenv("OPTICRAFT_ORGASM_ARRIVAL_PROVENANCE");
        return !value||value[0]!='0';
    }();return enabled;
}
static bool procedural_visual_proof_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_PROCEDURAL_VISUAL_PROOF");return !v||v[0]!='0';}();
    return enabled;
}
static bool retain_procedural_arrival_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_RETAIN_PROCEDURAL_ARRIVAL");return !v||v[0]!='0';}();
    return enabled&&procedural_visual_proof_enabled()&&arrival_provenance_enabled();
}
static bool exact_visual_enabled()noexcept{
    static const bool enabled=[]{
        const char* f=std::getenv("OPTICRAFT_ORGASM_EXACT_VISUAL");
        // Exact, normal voxel GPU meshing is independent of the experimental
        // coarse surface overlay. It is the default Vulkan V9 path.
        return !f||std::string_view(f)=="1";
    }();
    return enabled;
}
void Chunk_Manager::publish_chunk_result(Chunk_Result result,bool visualPriority) {
    if(exact_visual_enabled()&&m_vulkan_primary_worker.load(std::memory_order_relaxed)&&visualPriority&&result.chunk&&!result.chunk->is_modified()&&
       (arrival_provenance_enabled()?(!result.from_storage&&result.timing.path!=Chunk_Residency::Pipeline_Path::None):
        result.timing.path==Chunk_Residency::Pipeline_Path::GenerationSelected))try{
        const auto& c=*result.chunk;const auto p=result.position;
        result.visual_image=OptiCraft::Vulkan::capture_visual_chunk(c,
            {int32_t(c.get_dimension_id()),p.x,p.y,p.z},
            {c.get_instance_id(),c.get_blocks_version(),c.get_dirty_epoch(),c.interactive_mesh_epoch()});
    }catch(const std::bad_alloc&){}
    // Private result: compute local liquid wake-up candidates off the owner.
    // External neighbor planes are intentionally not sampled until commit.
    if(result.chunk){
        const auto& grid=result.chunk->get_blocks();
        const auto& registry=Block_Registry::get_instance();
        const auto* liquid=registry.liquid_table();
        const auto* passable=registry.fluid_passable_table();
        const size_t cap=registry.id_capacity();
        const auto isLiquid=[&](Block_ID id){return size_t(id)<cap&&liquid[id]!=0;};
        const auto canReceive=[&](Block_ID id){return id==static_cast<Block_ID>(Block_Types::Air)||size_t(id)>=cap||passable[id]!=0;};
        const auto* emission=registry.light_emission_table();
        const auto emitting=[&](Block_ID id){return size_t(id)<cap&&emission[id]!=0;};
        const auto flame=[&](Block_ID id){return size_t(id)<cap&&Torch_Flame::active(static_cast<Block_Types>(id));};
        const bool liquids=grid.any_used_block(isLiquid);
        const bool sources=grid.any_used_block([&](Block_ID id){return emitting(id)||flame(id);});
        if(liquids||sources){
            static_assert(Chunk_Block_Grid::voxel_count==Arrival_Source_Masks::volume);
            static thread_local std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
            grid.unpack(flat.data());
            if(liquids)try{
                auto mask=Arrival_Liquid_Masks::prepare(std::span<const Block_ID>(flat),isLiquid,canReceive);
                result.liquid_masks=std::make_unique<Arrival_Liquid_Masks::Prepared>(std::move(mask));
            }catch(const std::bad_alloc&){}
            if(sources)try{
                auto masks=Arrival_Source_Masks::Prepared::make(std::span<const Block_ID>(flat),emitting,flame);
                result.source_masks=std::make_unique<Arrival_Source_Masks::Prepared>(std::move(masks));
            }catch(const std::bad_alloc&){}
        } // allocation failures preserve the exact owner fallback

    }
    if(Mesh_Trace::on() && result.chunk && result.chunk->has_blocks())
        Mesh_Trace::point("voxel_ready",result.position);
    for (;;) {
        try {
            // Admission and the world epoch share the lifecycle lock, even
            // when the completion queue has spare capacity.
            std::lock_guard lock(m_job_mutex);
            if (m_stop_workers || result.generation_id != m_generation_id) return;
            m_completed_jobs.push_retained(result);
            return;
        } catch (const std::bad_alloc&) {
            { std::lock_guard lock(m_job_mutex);
              if (m_stop_workers || result.generation_id != m_generation_id) return; }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

// A worker may wait for queue storage, but never while holding the world mutex.
// The epoch check and publication share the same lock as clear/stop.
bool Chunk_Manager::publish_generation_job(Generation_Job& job, int priority, uint64_t generation) {
    for (;;) {
        try {
            {
                std::lock_guard lock(m_job_mutex);
                if (m_stop_workers || generation != m_generation_id) return false;
                m_pending_job_count.fetch_add(1);
                try { m_pending_jobs.push_retained(job, priority); }
                catch (...) { m_pending_job_count.fetch_sub(1); throw; }
            }
            wake_workers();
            return true;
        } catch (const std::bad_alloc&) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

void Chunk_Manager::publish_mesh_result(Mesh_Result result) {
    const bool urgent = result.urgent || result.failed;
    std::unique_ptr<Mesh_Result> prioritized;
    for (;;) {
        try {
            // Allocate before taking the lifecycle lock; keep ownership on
            // overflow failure. Both completion lanes obey the same epoch.
            if (!urgent && !prioritized) prioritized = std::make_unique<Mesh_Result>(std::move(result));
            const auto generation = prioritized ? prioritized->generation_id : result.generation_id;
            {
                std::lock_guard lock(m_job_mutex);
                if (m_stop_workers || generation != m_generation_id) return;
                // Failure notices must not be confused with legitimate empty geometry.
                if (urgent) m_completed_urgent_mesh_jobs.push_retained(result);
                else {
                    const int priority = prioritized->priority;
                    m_completed_mesh_jobs.push_retained(prioritized, priority);
                }
            }
            return;
        } catch (const std::bad_alloc&) {
            {
                std::lock_guard lock(m_job_mutex);
                const auto generation = prioritized ? prioritized->generation_id : result.generation_id;
                if (m_stop_workers || generation != m_generation_id) return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

void Chunk_Manager::fail_region_preparation(const Region_Prep_Job& job) {
    std::vector<Chunk_Column_Job> waiting;
    {
        std::lock_guard lock(m_job_mutex);
        if (m_stop_workers || job.generation_id != m_generation_id) return;
        const auto active = m_regions_preparing.find(job.region_key);
        if (active == m_regions_preparing.end() || active->second.generation != job.generation_id || active->second.ticket != job.attempt) return;
        const auto columns = m_region_waiting_columns.find(job.region_key);
        if (columns != m_region_waiting_columns.end()) {
            waiting = std::move(columns->second);
            m_region_waiting_columns.erase(columns);
        }
        m_regions_preparing.erase(active);
        m_region_prep_queued_mask.erase(job.region_key);
        // Remove not-yet-started sibling work, without allocating.
        std::erase_if(m_pending_region_prep_jobs, [&](const Region_Prep_Job& pending) {
            return pending.region_key == job.region_key && pending.generation_id == job.generation_id && pending.attempt == job.attempt;
        });
    }
    for (const auto& column : waiting)
        for (const auto& chunk : column.chunks)
            publish_chunk_result({chunk.position,chunk.generation_id,nullptr,{},chunk.lease});
}

bool Chunk_Manager::enqueue_generation_column(Chunk_Column_Job column) {
    if(column.chunks.empty())return true;
    // Owner only transfers the compact descriptors and their existing leases.
    // Terrain/cache readiness belongs to the worker's region gate.
    const auto generation=column.generation_id;
    const int priority=column.priority==std::numeric_limits<int>::max()?0:column.priority;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if(m_stop_workers||generation!=m_generation_id)return false;
        Generation_Job item{std::move(column)};
        m_pending_job_count.fetch_add(1);
        try{m_pending_jobs.push_retained(item,priority);}
        catch(...){m_pending_job_count.fetch_sub(1);throw;}
    }
    wake_workers();return true;
}

bool Chunk_Manager::park_generation_column(Chunk_Column_Job& column,uint8_t missing_parts) {
    if(!missing_parts||column.chunks.empty())return false;
    const auto generation=column.generation_id;
    const auto key=generation_region_key_for_chunk(column.chunk_x,column.chunk_z);
    const int priority=column.priority==std::numeric_limits<int>::max()?0:column.priority;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if(m_stop_workers||generation!=m_generation_id)return false;
        auto& waiting=m_region_waiting_columns[key];
        // Allocate before moving the worker's sole result so a failed park
        // still owns its tickets and can report/retry the individual requests.
        if(waiting.size()==waiting.capacity())waiting.reserve(std::max(waiting.size()+1,waiting.capacity()*2));
        schedule_region_preparation_locked(column.chunk_x,column.chunk_z,generation,priority,key,missing_parts);
        column.region_waiting_parts=missing_parts;
        waiting.push_back(std::move(column));
    }
    wake_workers();return true;
}

// Caller holds m_job_mutex. Each regional subsystem is prepared by a separate task so
// cave carving and hydrology can occupy different workers at the same time.
void Chunk_Manager::schedule_region_preparation_locked(int chunk_x, int chunk_z,
        uint64_t generation_id, int priority, int64_t region_key, uint8_t missing_parts) {
    if (missing_parts == 0 || m_stop_workers || generation_id != m_generation_id) return;
    const auto active = m_regions_preparing.find(region_key);
    if (active == m_regions_preparing.end() || active->second.generation != generation_id) {
        m_regions_preparing[region_key] = {generation_id, ++m_region_prep_ticket};
        m_region_prep_queued_mask[region_key] = 0;
        // A queued speculative probe is superseded by the real ticket. If it
        // already started, keep the ticket but let other workers do unrelated
        // work until the probe releases its single producer identity.
        const auto oldSize=m_pending_region_prep_jobs.size();
        std::erase_if(m_pending_region_prep_jobs,[&](const auto& j){
            return j.speculative&&j.region_key==region_key&&j.generation_id==generation_id;
        });
        if(Mesh_Trace::on()){
            const auto removed=oldSize-m_pending_region_prep_jobs.size();
            if(removed)Mesh_Trace::event("org_region_probe_absorbed",chunk_x,chunk_z,removed);
            if(m_speculative_region_owner.blocks(m_speculative_region_active.load(std::memory_order_acquire),region_key,generation_id))
                Mesh_Trace::event("org_region_probe_join",chunk_x,chunk_z,missing_parts);
        }
    }
    m_regions_preparing.at(region_key).requested|=missing_parts;
    uint8_t& queued_mask = m_region_prep_queued_mask[region_key];
    // New earlier consumer inherits priority even when sibling work is queued.
    Chunk_Residency::boost_region(m_pending_region_prep_jobs,region_key,generation_id,
                                  m_regions_preparing.at(region_key).ticket,priority);
    for (const uint8_t part : {World_Generator::kRegionPartCaves,
                               World_Generator::kRegionPartRivers}) {
        if ((missing_parts & part) == 0 || (queued_mask & part) != 0) continue;
        Region_Prep_Job prep{chunk_x, chunk_z, generation_id, priority, region_key, part, m_regions_preparing.at(region_key).ticket};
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
    if (m_mesh_work_budget.pressure()) {
        if(m_world_generator)if(auto mailbox=m_world_generator->ridge_height_prefetch())
            mailbox->replaceForecast({}); // optional work only; active fence remains owned
        return;
    }
    if (!m_world_generator || m_player_chunk.x == std::numeric_limits<int>::min() ||
        m_world_generator->get_dimension().terrain!=Terrain_Mode::Noise || !m_world_generator->get_dimension().ground) return;

    const auto plan=Chunk_Residency::Region_Prewarm_Plan::predict(
        m_player_chunk.x,m_player_chunk.y,m_stream_forecast.exact?m_stream_forecast.origin[0]:16.f,
        m_stream_forecast.exact?m_stream_forecast.origin[2]:16.f,
        m_player_velocity.x,m_player_velocity.z,m_deadline_latency.horizon());
    uint8_t forecastParts=World_Generator::kRegionPartCaves|World_Generator::kRegionPartRivers;
    const bool verticalForecast=vertical_region_forecast_enabled();
    if(verticalForecast){
        const auto span=Chunk_Residency::region_forecast_vertical(m_player_chunk_y,m_vertical_half,
            Config::world_min_chunk_y,Config::world_max_chunk_y,Config::chunk_height,m_player_velocity.y,m_deadline_latency.horizon());
        forecastParts=0;
        for(int y=span.lo;y<=span.hi;++y)forecastParts|=m_world_generator->generation_region_parts_for_layer(y);
        // V9 caves are worker-local, never a regional prewarm dependency.
        if(m_world_generator->get_generation_algorithm()==9)forecastParts&=~World_Generator::kRegionPartCaves;
        if(Mesh_Trace::on())Mesh_Trace::event("org_region_forecast_vertical",span.lo,span.hi,forecastParts);
    }
    if(m_vulkan_primary_worker.load(std::memory_order_relaxed)){
        if(auto mailbox=m_world_generator->ridge_height_prefetch()){
            std::array<Worldgen_Ridge::Height_Prefetch::Region,Worldgen_Ridge::Height_Prefetch::forecastCap> desired{};
            static_assert(Chunk_Residency::Region_Prewarm_Plan::capacity<=desired.size());
            size_t count=0;
            for(size_t i=0;i<plan.count&&(forecastParts&World_Generator::kRegionPartRivers);++i){
                const auto& target=plan.targets[i];
                if(m_world_generator->ridge_height_region_needed(target.x,target.z))desired[count++]={target.x,target.z};
            }
            mailbox->replaceForecast(std::span<const Worldgen_Ridge::Height_Prefetch::Region>(desired).first(count));
            if(Mesh_Trace::on())Mesh_Trace::event("org_gpu_ridge_forecast",plan.count,count,plan.count-count);
        }
    }
    const auto key=[](int x,int z){return int64_t((uint64_t(uint32_t(x))<<32)|uint32_t(z));};
    const auto now=std::chrono::steady_clock::now();
    size_t offers=0,canceled=0,readySkips=0;
    static const bool skipReady=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_REGION_READY_SKIP");return !v||v[0]!='0';}();
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if(m_stop_workers||m_generation_id==0)return;
        // Speculative probes do not participate in the real consumer's
        // regional ownership/ticket. Discard only unstarted probes behind us.
        const size_t prior=m_pending_region_prep_jobs.size();
        if(verticalForecast)for(auto& j:m_pending_region_prep_jobs)if(j.speculative&&j.generation_id==m_generation_id){
            if(j.parts_mask!=forecastParts){
                auto& recent=m_prewarm_recent[(uint64_t(j.region_key)*0x9e3779b97f4a7c15ULL>>58)&63];
                if(recent.key==j.region_key&&recent.generation==m_generation_id)recent={};
                j.parts_mask=forecastParts;
            }
        }
        std::erase_if(m_pending_region_prep_jobs,[&](const auto& j){
            if(!j.speculative)return false;
            if(j.generation_id!=m_generation_id||!j.parts_mask)return true;
            for(size_t i=0;i<plan.count;++i)if(j.region_key==key(plan.targets[i].x,plan.targets[i].z))return false;
            return true;
        });
        canceled=prior-m_pending_region_prep_jobs.size();
        size_t count=std::count_if(m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),
            [](const auto& j){return j.speculative;});
        for(size_t i=0;i<plan.count&&count<12&&forecastParts;++i){
            const auto& target=plan.targets[i];const auto packed=key(target.x,target.z);
            if(m_regions_preparing.contains(packed))continue; // real consumer already owns prep
            if(m_speculative_region_owner.blocks(m_speculative_region_active.load(std::memory_order_acquire),packed,m_generation_id))continue;
            if(std::any_of(m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),
                [&](const auto& j){return j.speculative&&j.region_key==packed;}))continue;
            auto& recent=m_prewarm_recent[(uint64_t(packed)*0x9e3779b97f4a7c15ULL>>58)&63];
            if(recent.generation==m_generation_id&&recent.key==packed&&now<recent.next&&
               (!verticalForecast||recent.parts==forecastParts))continue;
            // V9 caves are local. Skip only actually ready river-region
            // leases; an unknown/contended cache must follow the old admission.
            // Optional prewarm never establishes authoritative readiness.
            if(skipReady&&forecastParts==World_Generator::kRegionPartRivers&&
               m_world_generator->get_generation_algorithm()==9&&
               m_world_generator->river_region_ready_for_forecast(target.x,target.z)){
                recent={packed,m_generation_id,now+std::chrono::milliseconds(750),forecastParts};
                ++readySkips;continue;
            }
            Region_Prep_Job job{};job.chunk_x=target.sample[0].x;job.chunk_z=target.sample[0].z;
            job.generation_id=m_generation_id;job.region_key=packed;job.speculative=true;
            job.priority=i==0?-4096:target.eta<.35f?-2048:Chunk_Residency::Forecast::background+int(target.eta*1000);
            job.parts_mask=forecastParts;
            job.sample_count=uint8_t(target.count);
            for(size_t j=0;j<target.count;++j)job.samples[j]={target.sample[j].x,target.sample[j].z};
            try{
                const auto at=std::upper_bound(m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),
                    job.priority,[](int priority,const Region_Prep_Job& p){return priority<p.priority;});
                m_pending_region_prep_jobs.insert(at,job);
                recent={packed,m_generation_id,now+std::chrono::milliseconds(750),forecastParts};
                ++count;++offers;
            }catch(const std::bad_alloc&){break;}
        }
    }
    if(Mesh_Trace::on())Mesh_Trace::event("org_region_forecast",plan.count,offers,canceled);
    if(readySkips&&Mesh_Trace::on())Mesh_Trace::event("org_region_forecast_ready_skip",readySkips,plan.count);
    if(offers)wake_workers();
}

void Chunk_Manager::request_generation_region(int chunk_x, int chunk_z) {
    if (m_mesh_work_budget.pressure() || !m_world_generator) return;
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
    if(generator.get_generation_algorithm()==5)return false; // V5 has a different ore classifier.
    if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.accepting()) return false;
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
        m_gpu_disabled.load() || !m_legacy_gpu_service.accepting() || m_gpu_inflight.load() >= 2) return false;
    batch.input = std::move(input);
    m_gpu_pending.emplace_back();
    m_gpu_pending.back() = std::move(batch);
    m_gpu_inflight.fetch_add(1);
    return true;
}

bool Chunk_Manager::finish_gpu_cpu_fallback() {
    if (!m_gpu_active) return true;
    m_gpu_active->cpu_fallback = true;
    bool published = false;
    try {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        publish_gpu_batch_locked(std::move(*m_gpu_active));
        published = true;
    } catch (const std::bad_alloc&) {
        // Already accepted jobs are moved out; keep the remaining batch and credit.
    }
    wake_workers();
    if (published) {
        m_gpu_active.reset();
        m_gpu_inflight.fetch_sub(1);
    }
    return published;
}

void Chunk_Manager::publish_gpu_batch_locked(Gpu_Batch&& batch) {
    if (m_stop_workers || batch.generation_id != m_generation_id) return;
    for (Chunk_Build_Job& build : batch.builds) {
        if (!build.chunk || !build.prepared) continue;
        const int priority = build.job.priority;
        Generation_Job item{std::move(build)};
        m_pending_job_count.fetch_add(1);
        try { m_pending_jobs.push_retained(item, priority); }
        catch (...) {
            m_pending_job_count.fetch_sub(1);
            build = std::move(std::get<Chunk_Build_Job>(item));
            throw;
        }
    }
}

bool Chunk_Manager::queue_gpu_validation(Gpu_Batch&& batch, std::vector<uint32_t>&& materials,
                                         Gpu_Material_Result::Encoding encoding) {
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        if (m_stop_workers || batch.generation_id != m_generation_id) return false;
        try { m_gpu_validation_pending.emplace_back(); }
        catch (const std::bad_alloc&) { return false; }
        m_gpu_validation_pending.back() = Gpu_Validation_Job{std::move(batch), std::move(materials),
                                                            encoding, m_gpu_validation_epoch};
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
        accepted=job.batch.overlay->sky_input.empty() && !job.batch.overlay->propagate &&
                 !job.batch.overlay->propagation_passes && job.batch.overlay->verify(job.materials,edits);
        if (accepted) {
            for (auto& build : job.batch.builds) {
                if (build.prepared_index != job.batch.overlay->level) continue;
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
                if(job.batch.overlay->reuse.ticket) {
                    m_gpu_pending.emplace_front();
                    m_gpu_pending.front() = std::move(job.batch);
                } else {
                    m_gpu_pending.emplace_back();
                    m_gpu_pending.back() = std::move(job.batch);
                }
                return; // the original credit now covers overlay submission and verification
            }
            publish_gpu_batch_locked(std::move(job.batch));
        }
        m_gpu_inflight.fetch_sub(1);
    }
    if (rejected) { try { LOG_WARN(overlay_phase ? "GPU worldgen: overlay parity failed, CPU replay" : "GPU worldgen: material parity check failed, CPU fallback"); } catch (...) {} }
    wake_workers();
}

void Chunk_Manager::clear_gpu_worldgen() {
    m_legacy_gpu_service.reset();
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

void Chunk_Manager::return_stalled_gpu_pending_to_cpu() {
    if (!m_legacy_gpu_service.split() || m_legacy_gpu_service.accepting()) return;
    bool wake = false;
    {
        std::scoped_lock lock(m_job_mutex, m_gpu_queue_mutex);
        if (m_legacy_gpu_service.accepting() || m_stop_workers) return;
        wake = return_legacy_gpu_pending(m_gpu_pending,
            [this](Gpu_Batch&& batch) { publish_gpu_batch_locked(std::move(batch)); },
            [this] { m_gpu_inflight.fetch_sub(1); });
    }
    if (wake) wake_workers();
}

void Chunk_Manager::pump_gpu_worldgen() {
    if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.service()) return;
    pump_gpu_worldgen_impl();
}

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
std::optional<Legacy_Gpu_Service::Loan> Chunk_Manager::lend_vulkan_worldgen(std::thread::id driver) const noexcept {
    if (!m_legacy_gpu_service.is_owner() || !m_legacy_gpu_worldgen_allowed ||
        !m_vulkan_primary || !m_vk_worldgen_runtime) return {};
    return m_legacy_gpu_service.lend_to(driver);
}

void Chunk_Manager::pump_vulkan_worldgen(const Legacy_Gpu_Service::Loan& loan) {
    // Only the Vulkan path runs on this lane. Legacy OpenGL compute must stay
    // on the thread with the GL context, including any residual active batch.
    if (!m_legacy_gpu_service.recognizes(loan) || !m_vulkan_primary ||
        !m_vk_worldgen_runtime || (m_gpu_active && !m_gpu_active->dispatched_vulkan)) return;
    if (!m_legacy_gpu_service.service(loan)) return;
    pump_gpu_worldgen_impl();
}
#endif

void Chunk_Manager::pump_gpu_worldgen_impl() try {
    if (!m_world_generator) return;
    if (m_gpu_active) {
        if (m_gpu_active->cpu_fallback) { finish_gpu_cpu_fallback(); return; }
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
            if (!handed_off) finish_gpu_cpu_fallback();
            else m_gpu_active.reset();
        }
        // Do not dispatch a new compute batch during a completion/readback frame.
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_gpu_queue_mutex);
        if (m_gpu_pending.empty()) return;
        m_gpu_active.emplace(std::move(m_gpu_pending.front()));
        m_gpu_pending.pop_front();
    }
    auto& batch = *m_gpu_active;
    if (batch.cpu_fallback || batch.generation_id != m_generation_id || m_gpu_disabled.load() || (m_vulkan_primary && !m_vk_worldgen_ready.load())) {
        finish_gpu_cpu_fallback();
        return;
    }
    // The worker owns extraction/packing; the render thread only submits the prepared data.
    const bool valid = batch.overlay ? m_vulkan_primary : (batch.input && batch.input->vulkan == m_vulkan_primary);
    batch.dispatched_vulkan = valid && (bool(batch.overlay) || batch.input->vulkan);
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
    batch.input.reset(); // start() synchronously copies input into its own buffers
    if (!started) {
        if (valid && !batch.overlay) {
            LOG_WARN("GPU worldgen: unavailable, returning column to CPU workers");
            m_gpu_disabled.store(true);
        }
        finish_gpu_cpu_fallback();
        return;
    }
    batch.started = std::chrono::steady_clock::now();
} catch (const std::exception&) {
    // Dispatch/readback failed. Disable acceleration for this world;
    // do not poll or dispatch this batch again, retain it for CPU publication.
    m_gpu_disabled.store(true);
    if (m_gpu_active) {
        m_gpu_active->cpu_fallback = true;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if (m_gpu_active->dispatched_vulkan) {
            if (m_vk_worldgen) m_vk_worldgen->abandon();
        } else
#endif
        if (m_gpu_worldgen) m_gpu_worldgen->abandon();
    }
}

void Chunk_Manager::disk_reader_loop() {
    // Пачка за раз: все чанки одного региона читаются за один проход, в порядке расположения на диске.
    constexpr size_t kReadBatch = Chunk_IO::kReadReserve;
    using Clock=std::chrono::steady_clock;
    using Ns=std::chrono::nanoseconds;
    const bool tracing=Mesh_Trace::on();
    while (true) {
        std::vector<Chunk_Job> batch;
        std::array<Clock::time_point,kReadBatch> queued;
        Clock::time_point dispatched;
        std::shared_ptr<const World_Generator> generatorLease;
        const World_Generator* generator = nullptr;
        const Texture_Atlas* atlas = nullptr;
        std::optional<World_File> world_file;
        std::string folder;
        uint64_t generation = 0;
        try {
            batch.reserve(kReadBatch);
            std::unique_lock<std::mutex> lock(m_job_mutex);
            m_job_available.wait(lock, [this] { return m_stop_workers || !m_pending_disk_reads.empty(); });
            if (m_stop_workers) return;
            // Снимок мира берём под тем же мьютексом, что и задачу (см. worker_loop).
            generatorLease = world_generator_snapshot();
            generator = generatorLease.get();
            atlas = m_texture_atlas;
            world_file = m_world_file;
            folder = m_generation_folder;
            generation = m_generation_id;
            const auto limit=m_pending_disk_reads.batch_limit(kReadBatch);
            if(tracing)dispatched=Clock::now();
            while (!m_pending_disk_reads.empty() && batch.size() < limit) {
                if(tracing)queued[batch.size()]=m_pending_disk_reads.queued_at();
                batch.push_back(m_pending_disk_reads.front());
                m_pending_disk_reads.pop_front();
            }
        } catch (const std::bad_alloc&) {
            { std::lock_guard lock(m_job_mutex); if (m_stop_workers) return; }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }

        std::vector<uint32_t> stages;
        std::array<bool, kReadBatch> handled{};
        // Keep trace output outside the scheduler lock.
        if(tracing)for(size_t i=0;i<batch.size();++i)
            Mesh_Trace::point("disk_wait",batch[i].position,
                std::chrono::duration_cast<Ns>(dispatched-queued[i]).count(),batch[i].priority,generation);
        try {
            const auto region = world_file->open_region(folder);
            std::vector<Region_File::Key> keys;
            std::vector<size_t> owners;   // индекс задачи в batch для каждого ключа
            for (size_t i = 0; i < batch.size(); ++i) {
                if (batch[i].generation_id != generation || !region || !generator) continue;
                keys.push_back({batch[i].position.x, batch[i].position.y, batch[i].position.z});
                owners.push_back(i);
            }

            std::vector<Resolved_Block_Light_Cache::Snapshot> resolved;
            std::vector<Resolved_Sky_Light_Cache::Snapshot> resolved_sky;
            std::vector<uint8_t> procedural;
            if (!keys.empty()){
                const auto start=tracing ? Clock::now() : Clock::time_point{};
                try {
                    m_chunk_io->read_batch(region, keys, stages,&resolved,&resolved_sky,&procedural);
                } catch (...) {
                    if(tracing)Mesh_Trace::event("disk_batch",keys.size(),
                        std::chrono::duration_cast<Ns>(Clock::now()-start).count(),-1,generation);
                    throw;
                }
                if(tracing)Mesh_Trace::event("disk_batch",keys.size(),
                    std::chrono::duration_cast<Ns>(Clock::now()-start).count(),
                    std::count(stages.begin(),stages.end(),Chunk_IO::kNone),generation);
            }

            // Задачи, которые не удалось прочитать или построить, уходят генератору; устаревшие — отбрасываются.
            const auto order=Chunk_Residency::disk_publish_order<kReadBatch>(keys.size(),
                [&](size_t i){return batch[owners[i]].priority;},
                [&](size_t i){return int(bool(resolved[i]))+int(bool(resolved_sky[i]));});
            for (size_t rank = 0; rank < keys.size(); ++rank) {
                const size_t k=order[rank];
                const Chunk_Job& job = batch[owners[k]];
                if (stages[k] == Chunk_IO::kNone) {
                    if (!m_chunk_io->confirm_unsaved(region, keys[k]) || !requeue_generation(job))
                        publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                    handled[owners[k]] = true;
                    continue;
                }

                Chunk_Ptr chunk(m_chunk_pool->acquire(job.position.x, job.position.y, job.position.z, *generator),
                                Chunk_Slot_Release{m_chunk_pool.get()});
                if (!chunk) {
                    m_chunk_io->release_stage(stages[k]);
                    stages[k] = Chunk_IO::kNone;
                    publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                    handled[owners[k]] = true;
                    continue;
                }
                chunk->get_blocks_mutable() = m_chunk_io->stage(stages[k]);
                m_chunk_io->release_stage(stages[k]);
                stages[k] = Chunk_IO::kNone;
                chunk->recalculate_metadata();
                chunk->clear_modified();
                chunk->set_texture_atlas(atlas);
                // Cache misses are resolved by the live Light_System only.
                // OPCR receives a verified snapshot after the live wave finishes.
                if(tracing)chunk->trace_disk_channels(bool(resolved[k]),bool(resolved_sky[k]));
                const auto lightStart=tracing ? Clock::now() : Clock::time_point{};
                Light_System::initialize_disk_worker_light(*chunk,*generator,*m_chunk_io,region,std::move(resolved[k]),std::move(resolved_sky[k]));
                if(tracing)Mesh_Trace::point("disk_light_worker",job.position,
                    std::chrono::duration_cast<Ns>(Clock::now()-lightStart).count(),generation);

                publish_chunk_result({job.position, job.generation_id, std::move(chunk),job.timing,job.lease,true,bool(procedural[k])},job.surface_sample);
                handled[owners[k]] = true;
            }
            // Задачи без ключа (старый мир или нет региона): пусть решает генератор, он же проверит легаси-файлы.
            for (size_t i = 0; i < batch.size(); ++i) {
                if (!handled[i] && batch[i].generation_id == generation) {
                    if (!requeue_generation(batch[i])) publish_chunk_result({batch[i].position,batch[i].generation_id,nullptr,{},batch[i].lease});
                    handled[i] = true;
                }
            }
        } catch (...) {
            for (auto& index : stages) {
                if (index != Chunk_IO::kNone) m_chunk_io->release_stage(index);
                index = Chunk_IO::kNone;
            }
            for (size_t i = 0; i < batch.size(); ++i)
                if (!handled[i] && batch[i].generation_id == generation)
                    publish_chunk_result({batch[i].position,batch[i].generation_id,nullptr,{},batch[i].lease});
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
        std::unique_ptr<Mesh_Job> pending_mesh;
        bool has_generation_job = false;
        bool has_build_job = false;
        bool has_region_prep_job = false;
        struct SpeculativeRelease {
            Chunk_Manager& manager;bool held=false;
            ~SpeculativeRelease(){
                if(held){manager.m_speculative_region_active.store(false,std::memory_order_release);manager.wake_workers();}
            }
        } speculativeRelease{*this};
        bool has_mesh_job = false;
        std::shared_ptr<const World_Generator> generatorLease;
        const World_Generator* generator = nullptr;
        std::optional<World_File> world_file;
        std::string generation_folder;
        bool mesh_dedicated=false;
        {
            std::unique_lock<std::mutex> lock(m_job_mutex);
            m_sleepers.fetch_add(1);
            m_job_available.wait(lock, [this, dedicated_gl_input] {
                if (m_stop_workers) return true;
                if (dedicated_gl_input && !m_vulkan_primary_worker.load(std::memory_order_relaxed)) return m_pending_mesh_count.load() > 0;
                if (!m_gpu_validation_pending.empty()) return true;
                if(!m_pending_region_prep_jobs.empty()&&std::any_of(
                    m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),[&](const auto& j){
                        return Chunk_Residency::region_prep_eligible(j.speculative,j.priority,m_pending_job_count.load(),
                            m_speculative_region_active.load(std::memory_order_acquire),m_speculative_region_owner,j.region_key,j.generation_id);
                    }))return true;
                if (m_pending_mesh_count.load() > 0) return true;
                return m_pending_job_count.load() > 0;
            });
            m_sleepers.fetch_sub(1);
            if (m_stop_workers) return;
            mesh_dedicated=dedicated_gl_input && !m_vulkan_primary_worker.load(std::memory_order_relaxed);
            if (!mesh_dedicated && !m_gpu_validation_pending.empty()) {
                gpu_validation.emplace(std::move(m_gpu_validation_pending.front()));
                m_gpu_validation_pending.pop_front();
                generatorLease = world_generator_snapshot();
                generator = generatorLease.get();
            } else if (!mesh_dedicated && !m_pending_region_prep_jobs.empty()) {
                const bool probeActive=m_speculative_region_active.load(std::memory_order_acquire);
                auto selected=std::find_if(m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),
                    [&](const auto& j){return !j.speculative&&Chunk_Residency::region_prep_eligible(false,j.priority,
                        m_pending_job_count.load(),probeActive,m_speculative_region_owner,j.region_key,j.generation_id);});
                if(selected==m_pending_region_prep_jobs.end()&&!probeActive){
                    selected=std::min_element(m_pending_region_prep_jobs.begin(),m_pending_region_prep_jobs.end(),
                        [](const auto& a,const auto& b){return a.priority<b.priority;});
                    if(selected!=m_pending_region_prep_jobs.end()&&selected->priority>=0&&m_pending_job_count.load()>8)
                        selected=m_pending_region_prep_jobs.end();
                    if(selected!=m_pending_region_prep_jobs.end()){
                        m_speculative_region_owner={selected->region_key,selected->generation_id};
                        m_speculative_region_active.store(true,std::memory_order_release);speculativeRelease.held=true;
                    }
                }
                if(selected!=m_pending_region_prep_jobs.end()){
                    region_prep_job=*selected;m_pending_region_prep_jobs.erase(selected);has_region_prep_job=true;
                }
            }
            // Pop and retire the pending credit under the same lock as queue
            // reset/stop. Previously a worker could pop, then subtract AFTER
            // clear() reset the count to zero (size_t underflow). Only the
            // short scheduling operation is serialized, not chunk generation.
            if (!gpu_validation && !has_region_prep_job) {
                if (m_pending_mesh_count.load() > 0 &&
                    m_pending_mesh_jobs.try_pop(pending_mesh)) {
                    m_pending_mesh_count.fetch_sub(1);
                    has_mesh_job = bool(pending_mesh);
                }
                if (!has_mesh_job) {
                    if (mesh_dedicated || !m_pending_jobs.try_pop(generation_item)) continue;
                    m_pending_job_count.fetch_sub(1);
                    if (auto* column = std::get_if<Chunk_Column_Job>(&generation_item)) {
                        column_job = std::move(*column);
                    } else if (auto* build = std::get_if<Chunk_Build_Job>(&generation_item)) {
                        build_job = std::move(*build);
                        has_build_job = true;
                    }
                }
            }
        }

        if (gpu_validation) {
            try { validate_gpu_batch(std::move(*gpu_validation), generator); }
            catch (...) {
                // Validation may have partially published CPU build jobs. Only
                // jobs still owned by this batch need a failure notification.
                bool current = false;
                {
                    std::lock_guard lock(m_job_mutex);
                    if (gpu_validation->epoch == m_gpu_validation_epoch) {
                        m_gpu_inflight.fetch_sub(1);
                        current = !m_stop_workers && gpu_validation->batch.generation_id == m_generation_id;
                        if (current) m_gpu_disabled.store(true);
                    }
                }
                if (current) for (auto& build : gpu_validation->batch.builds) {
                    if (!build.chunk) continue; // already accepted by a CPU worker
                    const Chunk_Job job = build.job;
                    if (!build.prepared) {
                        publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                        continue;
                    }
                    // Discard only the uncommitted overlay. Validated prepared data
                    // is immutable here; the CPU build can finish without GPU readback.
                    build.overlay_result.clear();
                    build.overlay_edits = 0;
                    build.overlay_reference = {};
                    Generation_Job item{std::move(build)};
                    publish_generation_job(item, job.priority, job.generation_id);
                }
                wake_workers();
            }
            continue;
        }

        // Mark each column level only after a result or another owner has accepted it.
        const auto completed = [&](const Chunk_Job& job) {
            for (auto& item : column_job.chunks)
                if (item.position == job.position) { item.generation_id = 0; break; }
        };
        try {
        // Take a consistent world snapshot before touching a chunk or writing a save record.
        {
            std::lock_guard<std::mutex> lock(m_job_mutex);
            if (!has_mesh_job) {
                const uint64_t task_generation = has_build_job
                    ? build_job.job.generation_id
                    : (has_region_prep_job ? region_prep_job.generation_id : column_job.generation_id);
                has_generation_job = task_generation == m_generation_id;
            }
            generatorLease = world_generator_snapshot();
            generator = generatorLease.get();
            if (has_generation_job && !has_region_prep_job) {
                world_file.emplace(m_world_file);
                generation_folder = m_generation_folder;
            }
        }

        if (has_generation_job && has_region_prep_job) {
            if (!generator) { fail_region_preparation(region_prep_job); continue; }
            if(region_prep_job.speculative){
                generator->verify_ridge_height_candidate();
                const auto started=std::chrono::steady_clock::now();
                uint8_t remaining=region_prep_job.parts_mask,prepared=0;
                for(size_t i=0;i<region_prep_job.sample_count&&remaining;++i){
                    const auto [x,z]=region_prep_job.samples[i];
                    const uint8_t missing=generator->generation_region_missing_parts_for_chunk(x,z,remaining);
                    if(!missing)continue;
                    generator->prewarm_generation_region_parts_for_chunk(x,z,missing);
                    prepared|=missing;remaining&=~missing;
                }
                if(Mesh_Trace::on())Mesh_Trace::event("org_region_probe_complete",region_prep_job.chunk_x,region_prep_job.chunk_z,prepared,
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-started).count());
                continue; // never publishes or clears a real consumer's region ticket
            }
            const bool verticalGate=vertical_region_gate_enabled();
            generator->prewarm_generation_region_parts_for_chunk(
                region_prep_job.chunk_x, region_prep_job.chunk_z, region_prep_job.parts_mask,verticalGate);
            // Unlike a local dry-column probe, this describes the whole 256x256
            // region. A sibling request may consume hydrology in another X/Z.
            const uint8_t raw_missing = verticalGate?
                generator->generation_region_missing_parts_at(region_prep_job.chunk_x,region_prep_job.chunk_z):
                generator->generation_region_missing_parts_for_chunk(region_prep_job.chunk_x,region_prep_job.chunk_z);
            std::vector<Chunk_Column_Job> ready;
            {
                std::lock_guard<std::mutex> lock(m_job_mutex);
                const auto active = m_regions_preparing.find(region_prep_job.region_key);
                if (!m_stop_workers && region_prep_job.generation_id == m_generation_id &&
                    active != m_regions_preparing.end() && active->second.generation == region_prep_job.generation_id &&
                    active->second.ticket == region_prep_job.attempt) {
                    auto queued = m_region_prep_queued_mask.find(region_prep_job.region_key);
                    if (queued != m_region_prep_queued_mask.end())
                        queued->second = static_cast<uint8_t>(queued->second & ~region_prep_job.parts_mask);
                    const auto waiting = m_region_waiting_columns.find(region_prep_job.region_key);
                    const uint8_t outstanding=queued==m_region_prep_queued_mask.end()?0:queued->second;
                    const uint8_t missing_parts=verticalGate?(raw_missing&active->second.requested):raw_missing;
                    if (Chunk_Residency::region_handoff_ready(missing_parts,outstanding)) {
                        if (waiting != m_region_waiting_columns.end()) {
                            ready = std::move(waiting->second);
                            m_region_waiting_columns.erase(waiting);
                        }
                        m_regions_preparing.erase(active);
                        m_region_prep_queued_mask.erase(region_prep_job.region_key);
                    } else {
                        const int priority = waiting != m_region_waiting_columns.end() &&
                            !waiting->second.empty() ? waiting->second.front().priority : region_prep_job.priority;
                        if(missing_parts)schedule_region_preparation_locked(region_prep_job.chunk_x,
                            region_prep_job.chunk_z, region_prep_job.generation_id,
                            priority, region_prep_job.region_key, missing_parts);
                        if(verticalGate&&waiting!=m_region_waiting_columns.end()&&!waiting->second.empty()){
                            auto& columns=waiting->second;
                            // Allocate before transfers. On pressure leave all descriptors
                            // parked until the normal all-ready no-allocation handoff.
                            bool reserved=false;
                            try{ready.reserve(columns.size());reserved=true;}catch(const std::bad_alloc&){}
                            if(reserved){
                                static_assert(std::is_nothrow_move_constructible_v<Chunk_Column_Job> &&
                                              std::is_nothrow_move_assignable_v<Chunk_Column_Job>);
                                size_t keep=0;
                                for(size_t i=0;i<columns.size();++i){
                                    if(Chunk_Residency::region_waiter_ready(columns[i].region_waiting_parts,raw_missing))
                                        ready.push_back(std::move(columns[i]));
                                    else {if(keep!=i)columns[keep]=std::move(columns[i]);++keep;}
                                }
                                columns.resize(keep);
                            }
                        }
                        if(verticalGate&&!ready.empty()&&Mesh_Trace::on())
                            Mesh_Trace::event("org_region_partial_handoff",region_prep_job.chunk_x,region_prep_job.chunk_z,
                                ready.size(),missing_parts,outstanding);
                    }
                }
            }
            // Move the entire waiting list without allocations; retry queue admission
            // outside the world lock, retaining the exact prepared column descriptors.
            for (auto& column : ready) {
                if (column.chunks.empty()) continue;
                const int priority = column.priority == std::numeric_limits<int>::max() ? 0 : column.priority;
                const auto generation = column.generation_id;
                Generation_Job item{std::move(column)};
                publish_generation_job(item, priority, generation);
            }
            wake_workers();
            continue;
        }

        // One worker-side readiness query, not one on the simulation owner
        // plus another here. If cold, park the exact existing column and let
        // the regional producer run. Never wait for a cold regional future
        // in an ordinary generation worker.
        if(has_generation_job&&!has_build_job&&!has_region_prep_job&&generator&&!column_job.chunks.empty()){
            const auto start=std::chrono::steady_clock::now();
            uint8_t requested=3;
            if(vertical_region_gate_enabled()){
                requested=0;
                for(const auto& chunk:column_job.chunks)requested|=generator->generation_region_parts_for_layer(chunk.position.y);
                if(Mesh_Trace::on())Mesh_Trace::event("org_region_gate_vertical",column_job.chunk_x,column_job.chunk_z,requested,column_job.chunks.size());
            }
            const auto missing=generator->generation_region_missing_parts_for_chunk(column_job.chunk_x,column_job.chunk_z,requested);
            if(Mesh_Trace::on())Mesh_Trace::event("org_region_gate",column_job.chunk_x,column_job.chunk_z,missing,
                column_job.chunks.size(),std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
            if(missing){
                (void)park_generation_column(column_job,missing);
                continue;
            }
        }

        if (has_generation_job) {
            OC_ZONE("ChunkWorker::generate chunk");
            if (!generator) throw std::runtime_error("Missing world generator");
            const auto save_and_publish = [&](const Chunk_Job& job, Chunk_Ptr chunk,
                                              const std::shared_ptr<Region_File>& region, bool cache_seed=true) {
                if (!chunk) {
                    publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                    return;
                }
                const Region_File::Key key{job.position.x, job.position.y, job.position.z};
                // Procedural cache is optional under IO backpressure. These chunks were
                // just generated and have no player edits; never bypass pending revisions.
                if (region) {
                    Light_System::prepare_saved_roofs(*chunk,*generator,region);
                    Initial_Sky_Cache::Snapshot seed;
                    // Known-air fast path uses a different seed rule; do not
                    // substitute its result for the ordinary exact-height path.
                    static const bool cache_visual=[]{
                        const char* flag=std::getenv("OPTICRAFT_ORGASM_CACHE_VISUAL");
                        return flag&&flag[0]=='1';
                    }();
                    // Exact visual-only candidates are reproducible and never
                    // need a disk record just to be meshed. The ordinary cache
                    // is opportunistic: do not wait on the writer mutex.
                    if(!job.surface_sample||cache_visual){
                        if(cache_seed)seed=chunk->take_initial_sky_cache();
                        try{m_chunk_io->enqueue_procedural_write(region,key,chunk->get_blocks(),std::move(seed),true);}
                        catch(const std::bad_alloc&){}
                    }else if(Mesh_Trace::on())Mesh_Trace::point("org_visual_cache_skip",job.position);
                }
                publish_chunk_result({job.position, job.generation_id, std::move(chunk),job.timing,job.lease},job.surface_sample);
            };

            if (has_build_job) {
                if (!build_job.chunk || !build_job.prepared) {
                    publish_chunk_result({build_job.job.position,build_job.job.generation_id,nullptr,{},build_job.job.lease});
                    continue;
                }
                if (!build_job.overlay_result.empty()) {
                    build_job.chunk->adopt_generation_overlay(build_job.overlay_result,build_job.overlay_edits);
                    build_job.chunk->set_overlay_reference(std::move(build_job.overlay_reference));
                } else {
                    generator->generate_prepared_chunk(build_job.prepared, build_job.prepared_index,
                        *build_job.chunk);
                    const auto caveMask=generator->prepared_overlay_cave_mask(build_job.prepared,build_job.prepared_index);
                    build_job.chunk->finish_generation(false,true,caveMask?&*caveMask:nullptr);
                }
                Light_System::initialize_worker_light(*build_job.chunk, *generator, false,
                    generator->prepared_terrain_heights(build_job.prepared),true);
                const auto region = world_file->open_region(generation_folder);
                save_and_publish(build_job.job, std::move(build_job.chunk), region);
            } else {
                if (column_job.chunks.empty()) continue;
                struct Fresh_Chunk {
                    Chunk_Job job;
                    Chunk_Ptr chunk;
                };
                std::vector<Fresh_Chunk> fresh;
                fresh.reserve(column_job.chunks.size());
                const auto region = world_file->open_region(generation_folder);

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
                        publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                        completed(job);
                        continue;
                    }
                    chunk->set_texture_atlas(m_texture_atlas);
                    bool procedural=false;
                    const auto stored=World_Chunk_Read::load(*world_file,job.position.x,job.position.y,job.position.z,
                                                              generation_folder,chunk->get_blocks_mutable(),&procedural);
                    if (stored==World_Chunk_Read::Result::Loaded) {
                        chunk->recalculate_metadata();
                        chunk->clear_modified();
                        Light_System::initialize_worker_light(*chunk, *generator, false);
                        publish_chunk_result({job.position, job.generation_id, std::move(chunk),job.timing,job.lease,true,procedural},job.surface_sample);
                        completed(job);
                        continue;
                    }

                    if (stored!=World_Chunk_Read::Result::Absent || !region ||
                        !m_chunk_io->confirm_unsaved(region,{job.position.x,job.position.y,job.position.z})) {
                        publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
                        completed(job);
                        continue; // unreadable storage is not proof of absence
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
                        Light_System::initialize_worker_light(*chunk, *generator, true);
                        save_and_publish(job, std::move(chunk), region, false);
                        completed(job);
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
                    bool submitted = false;
                    try { submitted = try_submit_gpu_column(std::move(gpu_batch), *generator); }
                    catch (const std::bad_alloc&) { /* GPU acceleration is optional. */ }
                    if (submitted) {
                        for (const auto& item : fresh) completed(item.job);
                    } else {
                        for (Chunk_Build_Job& build : gpu_batch.builds) {
                            const Chunk_Job job = build.job;
                            Generation_Job item{std::move(build)};
                            if (publish_generation_job(item, job.priority, job.generation_id)) completed(job);
                        }
                    }
                }
            }
        } else if (has_mesh_job) {
            OC_ZONE("ChunkWorker::build mesh");
            const Mesh_Job& mesh_job = *pending_mesh;
            Mesh_Trace::point("gl_mesh_begin",mesh_job.position,mesh_job.seq);
            if (!m_texture_atlas) throw std::runtime_error("Missing texture atlas");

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
                // прямого света в m_light_system.recompute_sky_lighting): иначе грани у края окна темнеют.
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
            done.meshes.urgent_update = mesh_job.urgent;
            Mesh_Trace::point("gl_mesh_done",done.position,done.seq,done.meshes.gpu_words.size());
            publish_mesh_result(std::move(done));
        }
        } catch (...) {
            // Never expose partially initialized chunks/meshes. Owner-thread
            // failure handling clears only matching generation/instance/sequence.
            if (has_mesh_job) {
                const Mesh_Job& mesh_job = *pending_mesh;
                Mesh_Result failed{mesh_job.position, mesh_job.generation_id, {},
                    mesh_job.priority, mesh_job.dirty_epoch, mesh_job.instance_id,
                    mesh_job.seq, mesh_job.urgent, true};
                publish_mesh_result(std::move(failed));
            } else if (has_region_prep_job) {
                fail_region_preparation(region_prep_job);
            } else if (has_build_job) {
                publish_chunk_result({build_job.job.position,build_job.job.generation_id,nullptr,{},build_job.job.lease});
            } else {
                for (const auto& job : column_job.chunks)
                    if (job.generation_id != 0)
                        publish_chunk_result({job.position,job.generation_id,nullptr,{},job.lease});
            }
            try { LOG_WARN("Chunk worker task failed; owner will retry"); } catch (...) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

bool Chunk_Manager::is_chunk_loaded(int cx, int cy, int cz) const {
    return chunk_visible(cx,cy,cz) && m_chunks.contains(cx, cy, cz);
}

// The world owner alone reads chunk identity/epoch. A writer receipt carries
// no Chunk pointer and cannot clear a newer edit or a replacement instance.
void Chunk_Manager::collect_work_receipts() noexcept {
    for(auto& pending:m_work_snapshots)if(pending.receipt){
        const auto state=pending.receipt->state.load(std::memory_order_acquire);
        if(state==Chunk_IO::Live_Write_State::Pending)continue;
        auto* chunk=m_chunks.find(pending.position.x,pending.position.y,pending.position.z);
        const bool matches=chunk&&chunk->get_instance_id()==pending.instance&&
            chunk->work_snapshot_epoch()==pending.epoch;
        if(state==Chunk_IO::Live_Write_State::Durable&&matches)chunk->confirm_work_snapshot();
        else if(chunk&&chunk->get_instance_id()==pending.instance&&chunk->needs_work_snapshot())note_work_snapshot_dirty(*chunk);
        if(Mesh_Trace::on())Mesh_Trace::point("org_work_snapshot_ack",pending.position,
            int(state),matches?1:0);
        pending={};
    }
}
void Chunk_Manager::clear_work_receipts() noexcept {
    for(auto& pending:m_work_snapshots)pending={};
    m_work_snapshot_cursor=0;m_work_snapshot_next={};
    m_work_snapshot_hints.clear();
    m_autosave_preparing.store(false,std::memory_order_relaxed);
}
namespace {
bool dirty_save_hints_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_DIRTY_SAVE_HINTS");return !v||v[0]!='0';}();
    return enabled;
}
bool autosave_preflight_enabled() noexcept {
    static const bool enabled=[]{
        const char* flag=std::getenv("OPTICRAFT_ORGASM_EARLY_SAVE_STREAMING");
        // Experimental: actual travel did not establish a lower pause tail.
        return flag&&flag[0]=='1';
    }();
    return enabled;
}
}
void Chunk_Manager::note_work_snapshot_dirty(const Chunk& chunk)const noexcept{
    if(dirty_save_hints_enabled()&&chunk.needs_work_snapshot())
        (void)m_work_snapshot_hints.push({chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z(),chunk.get_instance_id()});
}
void Chunk_Manager::advance_work_snapshots(){
    static const bool enabled=[]{
        const char* flag=std::getenv("OPTICRAFT_ORGASM_EARLY_SAVE");
        return !flag||flag[0]!='0';
    }();
    const bool busy=m_requested_chunks.size()>=std::max<size_t>(1,max_inflight_chunks()/4);
    const bool due=m_autosave_preparing.load(std::memory_order_relaxed);
    const bool hintedDue=dirty_save_hints_enabled()&&due&&!m_work_snapshot_hints.empty();
    const bool oldPreflight=autosave_preflight_enabled()&&due;
    const bool preflight=oldPreflight||hintedDue;
    // Collision/arrival and memory gates stay absolute; only the speculative
    // backlog gate can be bypassed in the bounded preparation window.
    // Caller already checks owner time <4ms, below still 64 probes/one offer.
    if(!enabled||!m_gpu_persistence_region||m_mesh_work_budget.pressure()||m_chunk_arrival.pending()||
       m_chunks.empty()||(busy&&!preflight)){
        if(preflight&&Mesh_Trace::on())Mesh_Trace::event("org_work_snapshot_preflight_gate",
            enabled,bool(m_gpu_persistence_region),m_mesh_work_budget.pressure(),m_chunk_arrival.pending(),busy,m_chunks.size());
        return;
    }
    const auto now=std::chrono::steady_clock::now();
    if(now<m_work_snapshot_next)return;
    auto available=std::find_if(m_work_snapshots.begin(),m_work_snapshots.end(),[](const auto& p){return !p.receipt;});
    if(available==m_work_snapshots.end())return;
    m_work_snapshot_next=now+std::chrono::milliseconds(hintedDue?15:50);
    // Dense resident cursor: bounded 64 probes and one immutable block snapshot.
    // Light cache is optional and reconstructed/verified independently; no
    // synchronous halo capture/solver is introduced into this speculative path.
    const size_t count=m_chunks.size();
    if(preflight&&Mesh_Trace::on())Mesh_Trace::event("org_work_snapshot_preflight_scan",count,busy,m_requested_chunks.size());
    struct Quiet {uint64_t owner=0,instance=0,epoch=0;std::chrono::steady_clock::time_point since{};};
    static thread_local std::array<Quiet,256> quiet{};
    enum class Offer {Skip,Retry,Blocked,Written};
    const auto consider=[&](const glm::ivec3& pos,const Chunk* chunk,bool hinted){
        if(!chunk||!chunk->needs_work_snapshot())return Offer::Skip;
        if(pair_edit_pins(pos))return Offer::Retry;
        if(std::any_of(m_work_snapshots.begin(),m_work_snapshots.end(),
            [&](const auto& p){return p.receipt&&p.position==pos;}))return Offer::Skip;
        auto& q=quiet[(chunk->get_instance_id()*0x9e3779b97f4a7c15ULL>>56)&255];
        const auto epoch=chunk->work_snapshot_epoch();
        if(q.owner!=m_chunk_lookup_identity||q.instance!=chunk->get_instance_id()||q.epoch!=epoch){
            q={m_chunk_lookup_identity,chunk->get_instance_id(),epoch,now};
            if(!preflight)return Offer::Retry;
        }
        if(!preflight&&now-q.since<std::chrono::milliseconds(250))return Offer::Retry;
        try{
            auto receipt=std::make_shared<Chunk_IO::Live_Write_Receipt>();
            const auto stamp=chunk->work_snapshot_epoch();
            if(!m_chunk_io->enqueue_live_write(m_gpu_persistence_region,{pos.x,pos.y,pos.z},
                    chunk->get_blocks(),{},true,receipt))return Offer::Blocked;
            *available={pos,chunk->get_instance_id(),stamp,std::move(receipt)};
            if(Mesh_Trace::on()){
                Mesh_Trace::point("org_work_snapshot_offer",pos,stamp);
                if(preflight)Mesh_Trace::point("org_work_snapshot_prepare_offer",pos,stamp,m_requested_chunks.size(),busy);
                if(hinted)Mesh_Trace::point("org_work_snapshot_hint_offer",pos,stamp,m_work_snapshot_hints.size(),preflight);
            }
            return Offer::Written;
        }catch(const std::bad_alloc&){return Offer::Blocked;}
    };
    // Try a bounded batch of hot dirty-coordinate hints first. Unload/reuse,
    // stale receipts and ring overflow cannot affect exhaustive save_all.
    if(dirty_save_hints_enabled()){
        static const bool burst=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_DIRTY_SAVE_BURST");return !v||v[0]!='0';}();
        // Due window only: reuse the existing bounded receipts and queue.
        // A dense snapshot can consume the entire time allowance by itself.
        // Never start another copy after that limit or when IO admission blocks.
        const size_t cap=hintedDue&&burst?3u:1u;
        const auto scanStart=std::chrono::steady_clock::now();
        size_t offered=0;
        const size_t hints=std::min<size_t>(m_work_snapshot_hints.size(),16);
        const auto report=[&]{
            if(offered&&hintedDue&&Mesh_Trace::on())Mesh_Trace::event("org_work_snapshot_burst",offered,
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-scanStart).count(),
                m_work_snapshot_hints.size());
        };
        for(size_t i=0;i<hints;++i){
            auto hint=m_work_snapshot_hints.pop();if(!hint)break;
            auto* chunk=m_chunks.find(hint->x,hint->y,hint->z);
            if(!chunk||chunk->get_instance_id()!=hint->instance)continue;
            const auto status=consider({hint->x,hint->y,hint->z},chunk,true);
            if(status==Offer::Retry||status==Offer::Blocked)(void)m_work_snapshot_hints.push(*hint);
            if(status==Offer::Blocked){report();return;}
            if(status==Offer::Written){
                ++offered;
                if(offered>=cap||std::chrono::steady_clock::now()-scanStart>=std::chrono::microseconds(200)){report();return;}
                available=std::find_if(m_work_snapshots.begin(),m_work_snapshots.end(),[](const auto& p){return !p.receipt;});
                if(available==m_work_snapshots.end()){report();return;}
            }
        }
        if(offered){report();return;}
    }
    // Targeted deadline bypass never admits an unrelated speculative scan
    // during a busy frame. Explicit legacy early-streaming flag retains its path.
    if(busy&&!oldPreflight)return;
    for(size_t probes=0;probes<std::min<size_t>(count,64);++probes){
        if(m_work_snapshot_cursor>=count)m_work_snapshot_cursor=0;
        const auto [pos,chunk]=m_chunks.resident_at(m_work_snapshot_cursor++);
        const auto status=consider(pos,chunk,false);
        if(status==Offer::Written||status==Offer::Blocked)return;
    }
}

bool Chunk_Manager::save_chunk_to_disk(const Chunk& chunk,bool force) const {
    // Dirty means the working region may not contain this edit yet. Keep
    // authored provenance separate: it also controls GPU ownership transfer.
    if (!chunk.needs_work_snapshot()) return true;

    // Главный поток не ждёт диск: блоки копируются в буфер, а пачку пишет писатель Chunk_IO.
    const Region_File::Key key{chunk.get_chunk_x(), chunk.get_chunk_y(), chunk.get_chunk_z()};
    const auto region=m_gpu_persistence_region?m_gpu_persistence_region:
        (force?m_world_file.open_region(m_generation_folder):std::shared_ptr<Region_File>{});
    if(!region)return false;
    static const bool early=[]{
        const char* flag=std::getenv("OPTICRAFT_ORGASM_EARLY_SAVE");
        return !flag||flag[0]!='0';
    }();
    // Existing edit/unload writes already carry the current immutable data.
    // Attach a receipt to those, rather than duplicating them with the scan.
    const glm::ivec3 pos{key.x,key.y,key.z};
    auto slot=std::find_if(m_work_snapshots.begin(),m_work_snapshots.end(),
        [&](const auto& p){return p.receipt&&p.position==pos;});
    if(early&&slot!=m_work_snapshots.end()&&slot->instance==chunk.get_instance_id()&&
       slot->epoch==chunk.work_snapshot_epoch()){
        const auto state=slot->receipt->state.load(std::memory_order_acquire);
        if(state==Chunk_IO::Live_Write_State::Pending||state==Chunk_IO::Live_Write_State::Durable)
            return true; // a forced barrier still drains and flushes this exact accepted revision
    }
    if(!force&&early&&slot==m_work_snapshots.end())
        slot=std::find_if(m_work_snapshots.begin(),m_work_snapshots.end(),[](const auto& p){return !p.receipt;});
    Chunk_IO::Live_Write_Receipt_Ptr receipt;
    if(!force&&early&&slot!=m_work_snapshots.end())
        try{receipt=std::make_shared<Chunk_IO::Live_Write_Receipt>();}catch(const std::bad_alloc&){}
    if (m_chunk_io->enqueue_live_write(region, key, chunk.get_blocks(),
        m_light_system.capture_save_light(chunk),!force,receipt)){
        if(receipt){
            *slot={pos,chunk.get_instance_id(),chunk.work_snapshot_epoch(),std::move(receipt)};
            if(Mesh_Trace::on())Mesh_Trace::point("org_work_snapshot_offer",pos,chunk.work_snapshot_epoch(),1);
        }
        return true;
    }

    // Backpressure: keep the live chunk dirty. Never drain or synchronously write in a tick.
    return false;
}

Chunk_Residency::Retention Chunk_Manager::unload_chunk(int cx, int cy, int cz) {
    using Reason=Chunk_Residency::Retention;
    if(m_chunk_arrival.contains({cx,cy,cz})){m_unload_backlog=true;return Reason::Arrival;}
    if(pair_edit_pins({cx,cy,cz})){m_unload_backlog=true;return Reason::PairEdit;}
    bool removed=false;
    if (Chunk* existing = m_chunks.find(cx, cy, cz)) {
        bool column_still_loaded = false;
        for (int stack_y = Config::world_min_chunk_y; stack_y <= Config::world_max_chunk_y; ++stack_y) {
            if (stack_y != cy && m_chunks.contains(cx, stack_y, cz)) { column_still_loaded = true; break; }
        }
        // Prepare all potentially allocating work while the live chunk and its
        // indices remain authoritative. The lighting retries are conservative
        // invalidations and are safe even if eviction must be deferred.
        try {
            if (!save_chunk_to_disk(*existing)) { m_unload_backlog = true; return Reason::SaveBackpressure; }
            if (m_unloaded_since_last_query.size() == m_unloaded_since_last_query.capacity()) {
                const auto size = m_unloaded_since_last_query.size();
                m_unloaded_since_last_query.reserve(size + std::max<size_t>(size, 16));
            }
            m_light_system.checkpoint_before_unload(*existing);
            m_light_system.prepare_unload(cx,cy,cz,column_still_loaded);
            set_hopper_chunk_active(cx, cy, cz, false); // transactional, last allocating step
        } catch (const std::bad_alloc&) {
            m_unload_backlog = true;
            return Reason::AllocationFailure;
        }
        // Commit: no allocations between removing residency and advancing the epoch.
        m_processing_entities.set_resident({cx, cy, cz}, false);
        m_chunks.erase(cx, cy, cz);
        m_fluids.retire_section(cx,cy,cz);
        removed=true;
        ++m_chunk_set_epoch;
        Mesh_Trace::event("org_drop",cx,cy,cz);
        m_light_system.commit_unload(cx,cy,cz,column_still_loaded);
        m_unloaded_since_last_query.push_back({cx, cy, cz});
    }
    m_requested_chunks.erase(cx, cy, cz);
    // Результат задачи, снятой для этого объекта, collect_finished_mesh_jobs отбросит по instance_id.
    // Чистка здесь нужна для состояния позиции: иначе, если на ней скоро появится новый чанк,
    // enqueue_mesh_rebuild решит, что для него уже что-то летит, и молча пропустит постановку задачи.
    m_pending_mesh_rebuilds.erase(cx, cy, cz);
    m_mesh_rebuild_requeue.erase(cx, cy, cz);
    return removed?Reason::Removed:Reason::Absent;
}

void Chunk_Manager::enqueue_chunk_load(int cx, int cy, int cz) {
    if (m_chunks.contains(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
        cpu_generation_excluded({cx,cy,cz})) return;
    if (!m_world_generator) {
        LOG_ERROR("Chunk_Manager::enqueue_chunk_load: World_Generator is not set");
        return;
    }
    const int priority = chunk_job_priority(cx, cy, cz);
    const Chunk_Job chunk{{cx, cy, cz}, m_generation_id, priority};
    if (!enqueue_chunk_column_load(cx, cz, std::span<const Chunk_Job>(&chunk,1))) {
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
}

bool Chunk_Manager::enqueue_chunk_column_load(int cx, int cz, std::span<const Chunk_Job> requested) {
    if (!m_world_generator || requested.empty()) return true;
    try {
        Chunk_Column_Job generation_column;
        generation_column.chunk_x = cx;
        generation_column.chunk_z = cz;
        generation_column.generation_id = m_generation_id;
        generation_column.priority = std::numeric_limits<int>::max();
        generation_column.chunks.reserve(requested.size());
        std::vector<std::pair<glm::ivec3,uint64_t>> marked;
        marked.reserve(requested.size());
        const auto region = m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder);
        bool admitted_disk_read = false;
        for (const Chunk_Job& input : requested) {
            const int cy = input.position.y;
            if (input.position.x != cx || input.position.z != cz ||
                m_chunks.contains(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
                cpu_generation_excluded({cx,cy,cz})) continue;
            const Region_File::Key key{cx, cy, cz};
            const auto storage=region?m_chunk_io->try_admission(region,key):Region_File::Admission::Unknown;
            const bool disk=region&&storage!=Region_File::Admission::Absent;
            const bool uncertain=disk&&storage==Region_File::Admission::Unknown;
            const auto timing=capture_active()?Chunk_Residency::Request_Timing{}:
                Chunk_Residency::Request_Timing{std::chrono::steady_clock::now(),
                    disk?Chunk_Residency::Pipeline_Path::DiskSelected:Chunk_Residency::Pipeline_Path::GenerationSelected};
            Chunk_Job job{{cx,cy,cz},m_generation_id,
                input.priority>=0?input.priority:chunk_job_priority(cx,cy,cz),timing};
            job.visual_priority=input.visual_priority;job.surface_sample=input.surface_sample;
            if (disk) {
                // Contention is routed to the disk worker for authoritative
                // classification; reserve for a possible generation fallback.
                job.lease=m_request_budget.reserve(uncertain?Chunk_Residency::Request_Budget::generation_bytes:
                    Chunk_Residency::Request_Budget::disk_bytes);
                if(!job.lease)return false;
                const auto ticket=job.lease.ticket();
                if(!m_requested_chunks.insert(cx,cy,cz,ticket))return false;
                try {
                    std::lock_guard<std::mutex> lock(m_job_mutex);
                    if (m_stop_workers) { m_requested_chunks.erase(cx,cy,cz,ticket); return false; }
                    m_pending_disk_reads.push_back(job);
                } catch (...) { m_requested_chunks.erase(cx,cy,cz,ticket); throw; }
                admitted_disk_read = true;
                m_job_available.notify_all();
            } else {
                if (std::any_of(generation_column.chunks.begin(),generation_column.chunks.end(),
                    [&](const auto& j){return j.position.y==cy;})) continue;
                generation_column.priority = std::min(generation_column.priority, job.priority);
                generation_column.chunks.push_back(job);
            }
        }
        if (!generation_column.chunks.empty()) {
            try {
                bool admitted=true;
                for (auto& job : generation_column.chunks) {
                    const auto p=job.position;
                    job.lease=m_request_budget.reserve(Chunk_Residency::Request_Budget::generation_bytes+
                        ((m_vulkan_primary&&exact_visual_enabled()&&job.surface_sample)?(200ull<<10):0));
                    if(!job.lease){admitted=false;break;}
                    const auto ticket=job.lease.ticket();
                    if(!m_requested_chunks.insert(p.x,p.y,p.z,ticket)){admitted=false;break;}
                    marked.emplace_back(p,ticket); // reserved before inserting any markers
                }
                if (admitted && enqueue_generation_column(std::move(generation_column))) return true;
            } catch (...) {
                for (const auto& [p,ticket]:marked)m_requested_chunks.erase(p.x,p.y,p.z,ticket);
                throw;
            }
            for (const auto& [p,ticket]:marked)m_requested_chunks.erase(p.x,p.y,p.z,ticket);
            return false;
        }
        // Disk-only prewarm is speculative; a failure cannot revoke admitted reads.
        if (admitted_disk_read) {
            try { request_generation_region(cx,cz); } catch (const std::bad_alloc&) {}
        }
        return true;
    } catch (const std::bad_alloc&) {
        m_job_available.notify_all(); // a partial region prewarm may have been accepted
        return false;
    }
}

int Chunk_Manager::chunk_job_priority(int cx, int cy, int cz) const {
    if (m_player_chunk.x == std::numeric_limits<int>::min() || capture_active()) return 0;
    return m_stream_forecast.priority(cx-m_player_chunk.x,cy-m_player_chunk_y,cz-m_player_chunk.y);
}

size_t Chunk_Manager::max_inflight_chunks() const {
    const unsigned int hw = available_cpu_threads();
    const size_t base = hw <= 4 ? 24u : (hw <= 8 ? 48u : 96u);
    // A small look-ahead bonus helps fast flight, but unlike the old +1 per block/s
    // rule it cannot flood a modest CPU with hundreds of speculative chunk jobs.
    const size_t speed_bonus = static_cast<size_t>(std::clamp(
        glm::length(m_player_velocity) / 25.0f, 0.0f, 16.0f));
    return m_request_budget.can_reserve(Chunk_Residency::Request_Budget::disk_bytes)?
        m_mesh_work_budget.generation_capacity(base+speed_bonus):0;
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
    m_gpu_world_window_view.publish_settings(gpu_world_window_owner());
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
        if (!m_chunk_arrival.visible(key)) return;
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
    if (!capture_active() && m_player_chunk.x!=std::numeric_limits<int>::min()) {
        const auto window=gpu_world_window_owner();
        std::lock_guard lock(m_job_mutex);
        m_pending_disk_reads.update(window,m_stream_forecast,m_generation_id,
            [&](const auto& job){const auto p=job.position;m_requested_chunks.erase(p.x,p.y,p.z,job.lease.ticket());});
        Chunk_Residency::reprioritize_regions(m_region_waiting_columns,m_pending_region_prep_jobs,
            m_generation_id,m_player_chunk_y,
            [&](const auto& p){return Gpu_World_Streaming::visible(window,p.x,p.y,p.z);},
            [&](int x,int y,int z){return chunk_job_priority(x,y,z);},
            [&](const auto& job){const auto p=job.position;m_requested_chunks.erase(p.x,p.y,p.z,job.lease.ticket());});
    }
    // Re-score both not-yet-prepared columns and individual chunk-build tasks. When the player
    // moves, stale individual tasks are released (including their shared prepared context).
    m_pending_jobs.reprioritize([&](Generation_Job& item) -> std::optional<int> {
        if (auto* column = std::get_if<Chunk_Column_Job>(&item)) {
            // In-place filtering cannot allocate. Cancellation is idempotent on retry.
            std::erase_if(column->chunks, [&](const Chunk_Job& job) {
                const auto& p = job.position;
                if (is_chunk_wanted(p)) return false;
                m_requested_chunks.erase(p.x,p.y,p.z,job.lease.ticket());
                return true;
            });
            if (column->chunks.empty()) return std::nullopt;
            column->priority = std::numeric_limits<int>::max();
            for (auto& job : column->chunks) {
                const auto& p = job.position;
                job.priority = Chunk_Residency::visual_priority(chunk_job_priority(p.x,p.y,p.z),job.visual_priority);
                column->priority = std::min(column->priority, job.priority);
            }
            return column->priority;
        }
        auto& build = std::get<Chunk_Build_Job>(item);
        const auto& p = build.job.position;
        if (!is_chunk_wanted(p)) {
            m_requested_chunks.erase(p.x,p.y,p.z,build.job.lease.ticket());
            return std::nullopt;
        }
        return build.job.priority = Chunk_Residency::visual_priority(chunk_job_priority(p.x,p.y,p.z),build.job.visual_priority);
    }, &m_pending_job_count);
    wake_workers();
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
    m_pending_mesh_jobs.reprioritize([&](std::unique_ptr<Mesh_Job>& job) -> std::optional<int> {
        if (!job) return std::nullopt;
        const Chunk* target = get_chunk(job->position.x, job->position.y, job->position.z);
        const bool first_mesh = target && target->get_mesh_version() == 0;
        const bool lod_transition = target && !first_mesh &&
            job->lod_stride != target->get_meshes().lod_stride;
        return job->priority = mesh_job_priority(job->position, first_mesh, lod_transition, job->urgent);
    }, &m_pending_mesh_count);
    wake_workers();
}

void Chunk_Manager::reprioritize_completed_meshes() {
    OC_ZONE("ChunkMgr::reprioritize_completed_meshes");
    // Результат мог завершиться до резкого перемещения игрока. Не позволяем его старому
    // приоритету удерживать GPU hand-off впереди свежих чанков новой области.
    m_completed_mesh_jobs.reprioritize([&](std::unique_ptr<Mesh_Result>& result) -> std::optional<int> {
        if (!result) return std::nullopt;
        const Chunk* target = get_chunk(result->position.x, result->position.y, result->position.z);
        const bool same_instance = target && target->get_instance_id() == result->instance_id;
        const bool first_mesh = same_instance && target->get_mesh_version() == 0;
        const bool lod_transition = same_instance && !first_mesh &&
            result->meshes.lod_stride != target->get_meshes().lod_stride;
        return result->priority = mesh_job_priority(result->position, first_mesh, lod_transition, result->urgent);
    });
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
    // Do not leave a deduplication marker without a corresponding queue entry.
    m_urgent_mesh_list.push_back({cx, cy, cz});
    try { m_urgent_mesh_set.insert(cx, cy, cz); }
    catch (...) { m_urgent_mesh_list.pop_back(); throw; }
}

void Chunk_Manager::flush_urgent_mesh_rebuilds() {
    OC_ZONE("ChunkMgr::flush_urgent_mesh_rebuilds");
    // Do not drain and reconstruct the whole coordinate queue every frame
    // when the urgent budget is full. The untouched suffix remains deduplicated.
    for (size_t i = 0; i < Mesh_Work_Budget::urgent_request_limit &&
         !m_urgent_mesh_list.empty() && m_mesh_work_budget.can_admit(true); ++i) {
        const glm::ivec3 p = m_urgent_mesh_list.front();
        enqueue_mesh_rebuild(p.x, p.y, p.z, true);
        // If enqueue throws, the front and all later requests remain available.
        m_urgent_mesh_set.erase(p.x, p.y, p.z);
        m_urgent_mesh_list.pop_front();
    }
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

void Chunk_Manager::enqueue_mesh_rebuild(int cx, int cy, int cz, bool urgent, int lod_stride, Chunk* arrival_target) {
    OC_ZONE("ChunkMgr::enqueue_mesh_rebuild");
    if (m_vulkan_primary && !capture_active()) return; // Vulkan consumes raw voxel revisions
    const glm::ivec3 position{cx, cy, cz};
    // Only the last arrival stage may explicitly supply the private target.
    assert(!arrival_target || (m_chunk_arrival.contains(position) && m_chunks.find(cx,cy,cz)==arrival_target));
    Chunk* target = arrival_target ? arrival_target : get_chunk(cx, cy, cz);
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
    const bool already_pending = m_pending_mesh_rebuilds.contains(cx,cy,cz);

    // Backpressure BEFORE copying voxel/light snapshots. A per-frame enqueue
    // limit alone cannot bound memory while workers or the owner fall behind.
    if (!m_mesh_work_budget.can_admit(urgent)) {
        if (!target->is_mesh_dirty()) target->mark_mesh_dirty();
        m_dirty_scan_clean = false;
        // Retain the interactive request for the next owner update. The existing
        // coordinate set coalesces repeated edits, so no snapshot is allocated.
        if (urgent) request_urgent_mesh_rebuild(cx, cy, cz);
        return;
    }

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
    job.seq = target->get_mesh_seq_issued()+1;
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
            const auto& meta_entries=nb_blocks.packed_meta_entries();
            if(!meta_entries.empty()){
                for(const auto word:meta_entries){
                    const uint32_t linear=Chunk_MetaWord::index(word);
                    const uint8_t value=Chunk_MetaWord::value(word);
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
    Mesh_Trace::point("gl_mesh_queue",job.position,job.seq,priority);
    { OC_ZONE("enqueue: push job + wake workers");
    m_pending_mesh_rebuilds.insert(cx,cy,cz);
    // Allocate the immutable job first; reserve its credit before publication.
    // A worker can pop immediately, even before wake_workers().
    try {
        auto item = std::make_unique<Mesh_Job>(std::move(job));
        m_pending_mesh_count.fetch_add(1);
        try { m_pending_mesh_jobs.push_retained(item, priority); }
        catch (...) { m_pending_mesh_count.fetch_sub(1); throw; }
    } catch (...) {
        if (!already_pending) m_pending_mesh_rebuilds.erase(cx,cy,cz);
        throw;
    }
    // Only successful publication consumes a credit. A worker can finish before
    // this line, but the sole world owner cannot collect its result concurrently.
    m_mesh_work_budget.accepted(urgent);
    target->next_mesh_seq();
    wake_workers();
    }
}

bool Chunk_Manager::precipitation_open_column(glm::ivec3 from,bool air_only){
    if(!m_world_generator||!m_gpu_persistence_region||!m_chunk_io)return false;
    const auto first=get_chunk_coords_for_world(from.x,from.y,from.z);
    const int lx=from.x-first.x*Config::chunk_size,lz=from.z-first.z*Config::chunk_size;
    const auto& generator=*m_world_generator;
    const auto& dimension=generator.get_dimension();
    const auto obstruction=[air_only](Block_Types t){
        if(t==Block_Types::Air)return false;
        if(air_only)return true;
        const auto& p=get_block_props(t);
        return p.is_solid||p.state==Block_State::Liquid;
    };
    // Inspect complete resident data, including transparent solid blocks. Do not
    // synthesize air for pending player edits or unavailable saved chunks.
    for(int cy=first.y;cy<=Config::world_max_chunk_y;++cy){
        const int lo=std::max(from.y,cy*Config::chunk_height);
        const int hi=std::min(Config::world_max_y,(cy+1)*Config::chunk_height-1);
        if(lo>hi)continue;
        if(const auto* chunk=get_chunk(first.x,cy,first.z)){
            for(int y=lo;y<=hi;++y)if(obstruction(chunk->get_block(lx,y-cy*Config::chunk_height,lz)))return false;
        }else{
            const glm::ivec3 key(first.x,cy,first.z);
            if(cpu_generation_excluded(key)||m_chunk_io->try_has_saved(m_gpu_persistence_region,{key.x,key.y,key.z}))return false;
            // The unsaved chunks have no player-built roof. The procedural
            // query checks natural ground, liquids and the island body.
            if(dimension.terrain==Terrain_Mode::Noise&&lo>650&&lo>generator.get_height(from.x,from.z))continue;
            for(int y=lo;y<=hi;++y)if(obstruction(generator.get_block(from.x,y,from.z)))return false;
        }
    }
    return true;
}

std::optional<int> Chunk_Manager::rain_visual_floor(int wx,int wz,int y_low,int y_top,bool* solid_surface,bool* snow_surface){
    if(solid_surface)*solid_surface=false;
    if(snow_surface)*snow_surface=false;
    bool hits_full_cube=false;
    if(!m_world_generator||y_top>Config::world_max_y||y_low<Config::world_min_y||y_top<=y_low)
        return std::nullopt;
    const auto climate=Precipitation_Climate::at(m_world_generator,{wx,(y_low+y_top)/2,wz});
    if(climate==Precipitation_Climate::Kind::None)return std::nullopt;
    if(climate==Precipitation_Climate::Kind::Snow){
        if(!snow_surface)return std::nullopt;
        *snow_surface=true;
    }
    const auto from=get_chunk_coords_for_world(wx,y_low,wz);
    const auto to=get_chunk_coords_for_world(wx,y_top,wz);
    int floor=y_low;
    // Topmost obstruction wins, including glass, roofs with non-opaque
    // collision, and liquid surfaces. The current visible band must be loaded.
    for(int cy=to.y;cy>=from.y;--cy){
        const auto* chunk=get_chunk(from.x,cy,from.z);
        if(!chunk)return std::nullopt;
        const int base=cy*Config::chunk_height;
        const int lx=wx-from.x*Config::chunk_size,lz=wz-from.z*Config::chunk_size;
        bool found=false;
        for(int y=std::min(y_top,base+Config::chunk_height-1);y>=std::max(y_low,base);--y){
            const auto block=chunk->get_block(lx,y-base,lz);
            if(block==Block_Types::Air)continue;
            const auto& props=get_block_props(block);
            if(props.is_solid||props.state==Block_State::Liquid){
                floor=y+1;
                hits_full_cube=props.is_solid&&props.mesh_type==Block_Mesh_Type::Solid;
                found=true;break;
            }
        }
        if(found)break;
    }
    if(floor>=y_top-1||!precipitation_open_column({wx,y_top,wz}))return std::nullopt;
    if(solid_surface)*solid_surface=hits_full_cube;
    return floor;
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
        const auto region = m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder);
        if (region && !m_chunk_io->try_has_saved(region, Region_File::Key{position.x, position.y, position.z}) &&
            m_legacy_index.presence({position.x,position.y,position.z})==Chunk_Residency::Legacy_Index::Presence::Absent)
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
    m_gpu_world_window_view.publish_settings(gpu_world_window_owner());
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
    m_gpu_world_window_view.publish_settings(gpu_world_window_owner());
}

void Chunk_Manager::load_around(int player_cx, int player_cz) {
    OC_ZONE("ChunkMgr::load_around");
    const size_t cap = max_inflight_chunks();
    // Do not build a new large coordinate backlog during emergency RAM pressure.
    // Retain a retry marker; result collection/unloading still happens outside.
    if (cap == 0) { m_column_backlog_generation=0; m_load_backlog = true; return; }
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
        m_gpu_visual_center_y == m_player_chunk_y &&
        m_column_backlog_generation == m_generation_id;

    // Build and sort the window only when its key changes. Follow-up calls merely
    // drain this queue; they never rescan thousands of already-known columns.
    if (!backlog_matches) {
        OC_ZONE("Streaming::rebuild load queues");
        const Chunk_Residency::Square next{player_cx,player_cz,m_load_radius};
        const Chunk_Residency::Square old{m_column_backlog_center.x,m_column_backlog_center.y,m_load_radius};
        const int guard=std::min(m_load_radius,m_gpu_generation_cpu_radius+1);
        const Chunk_Residency::Square newGuard{next.x,next.z,guard},oldGuard{old.x,old.z,guard};
        const bool finite_dimension = m_world_generator &&
            (m_world_generator->get_dimension().terrain == Terrain_Mode::Nether ||
             m_world_generator->get_dimension().terrain == Terrain_Mode::End);
        const auto oldLevels=Chunk_Residency::levels(m_column_backlog_min_cy,m_column_backlog_max_cy);
        const auto newLevels=Chunk_Residency::levels(min_cy,max_cy);
        const bool slide=m_column_backlog_generation==m_generation_id &&
            m_column_backlog_radius==m_load_radius && (oldLevels&newLevels) &&
            m_gpu_visual_cpu_radius==m_gpu_generation_cpu_radius &&
            old.contains(player_cx,player_cz);
        // Finite dimensions retain saved edits even outside natural terrain.
        // When moving vertically, only layers joining/leaving the near band
        // change eligibility. Rediscover these, not every overlapping section.
        Chunk_Residency::Mask reclassify=0;
        if(slide && finite_dimension){
            auto changed=oldLevels&newLevels&(
                Chunk_Residency::levels(m_gpu_visual_center_y-1,m_gpu_visual_center_y+1)^
                Chunk_Residency::levels(m_player_chunk_y-1,m_player_chunk_y+1));
            while(changed){
                const int y=Chunk_Residency::first(changed);changed&=changed-1;
                if(!dimension_chunk_y_may_contain_terrain(m_world_generator,y))
                    reclassify|=Chunk_Residency::layer(y);
            }
        }
        const auto cursor=m_column_load_backlog_cursor;
        m_column_load_backlog_cursor = 0;
        m_column_backlog_center = {player_cx, player_cz};
        m_column_backlog_radius = m_load_radius;
        m_column_backlog_vertical_half = m_vertical_half;
        m_column_backlog_min_cy = min_cy;
        m_column_backlog_max_cy = max_cy;
        // A failed allocation must never validate a half-built plan.
        m_load_backlog=true;
        m_column_backlog_generation = 0;
        auto& columns = m_column_load_backlog;
        columns.reserve(static_cast<size_t>((m_load_radius * 2 + 1) * (m_load_radius * 2 + 1)) + 64);
        const auto region = finite_dimension
            ? (m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder))
            : std::shared_ptr<Region_File>{};
        const auto discover=[&](int cx,int cz,Chunk_Residency::Mask candidates){
                Chunk_Residency::Mask pending=0;
                // A square column uses every Y section in the configured Y band,
                // including distant mountain peaks (no horizontal ring taper).
                while(candidates){
                    const int cy=Chunk_Residency::first(candidates);
                    candidates&=candidates-1;
                    if (!dimension_chunk_y_may_contain_terrain(m_world_generator, cy) &&
                        std::abs(cy - m_player_chunk_y) > 1 && region &&
                        !m_chunk_io->try_has_saved(region, Region_File::Key{cx, cy, cz})) {
                        const auto legacy=m_legacy_index.presence({cx,cy,cz});
                        // Pending out-of-terrain discovery is deferred until
                        // the index settles; update_player_position rebuilds it.
                        if(legacy==Chunk_Residency::Legacy_Index::Presence::Absent ||
                           legacy==Chunk_Residency::Legacy_Index::Presence::Pending)continue;
                    }
                    if (m_chunks.contains(cx, cy, cz) || m_requested_chunks.contains(cx, cy, cz) ||
                        exact_visual_background(cx,cy,cz)||deferred_interior(cx,cy,cz)||cpu_generation_excluded({cx,cy,cz})) continue;
                    pending |= Chunk_Residency::layer(cy);
                }
                return pending;
        };
        const bool uniformPriority=capture_active() ||
            m_player_chunk.x==std::numeric_limits<int>::min();
        if(slide){
            Chunk_Residency::carry(columns,cursor,next,old,oldGuard,newGuard,oldLevels,newLevels,reclassify,
                [&](int x,int y,int z){return chunk_job_priority(x,y,z);},discover,
                uniformPriority ? nullptr : &m_stream_forecast,m_player_chunk_y);
        }else{
            columns.clear();
            for(int x=next.x-next.r;x<=next.x+next.r;++x)
                for(int z=next.z-next.r;z<=next.z+next.r;++z){
                    const auto pending=discover(x,z,newLevels);
                    if(pending)Chunk_Residency::append(columns,x,z,pending,
                        [&](int y){return chunk_job_priority(x,y,z);});
                }
        }
        Chunk_Residency::order(columns);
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
            OC_ZONE("Streaming::rebuild GPU queue");
            // Carry the fair scan forward by POSITION when this moving window
            // overlaps the previous one. The main cursor still starts at the
            // new nearest section. Without the second cursor, rapid flight can
            // reset every scan before its outer entries are ever considered.
            const size_t previousFairCursor=m_gpu_visual_fair_cursor;
            const bool hadFairPosition=m_gpu_visual_generation==m_generation_id &&
                previousFairCursor<m_gpu_visual_backlog.size();
            const glm::ivec3 previousFairPosition=hadFairPosition
                ? m_gpu_visual_backlog.at(previousFairCursor,true) : glm::ivec3{};
            m_gpu_visual_center={player_cx,player_cz};
            m_gpu_visual_center_y=m_player_chunk_y;
            m_gpu_visual_radius=m_load_radius;
            m_gpu_visual_cpu_radius=m_gpu_generation_cpu_radius;
            m_gpu_visual_vertical_half=m_vertical_half;
            m_gpu_visual_generation=0;
            m_gpu_visual_cursor=0;
            m_next_gpu_visual_retry={};
            // Eligibility in Y is common to all GPU columns. Keep resident
            // positions in this virtual array so retirement cannot leave holes.
            Chunk_Residency::Mask levels=0;
            for(int y=min_cy;y<=max_cy;++y)
                if(dimension_chunk_y_may_contain_terrain(m_world_generator,y) ||
                   std::abs(y-m_player_chunk_y)<=1)levels|=Chunk_Residency::layer(y);
            m_gpu_visual_backlog.reset(gpu_world_window_owner(),m_stream_forecast,levels,uniformPriority);
            if(m_surface_lane)m_surface_lane->restart();
            m_surface_preview_cursor=0;m_surface_parent_refused.clear();m_surface_refined_columns.clear();
            const auto fallback=GpuVisualScanPolicy::clampCursor(
                previousFairCursor,m_gpu_visual_backlog.size());
            m_gpu_visual_fair_cursor=hadFairPosition
                ? m_gpu_visual_backlog.relocate(previousFairPosition,fallback)
                : m_gpu_visual_backlog.size()/2;
            m_gpu_visual_generation=m_generation_id;
        }
        m_column_backlog_generation = m_generation_id;
    }

    const bool surfaceCpu=prepare_surface_hints(true);
    // Cave transition can revoke the deferred plan while preparing hints.
    // Rebuild next update instead of consuming a now-incomplete ordinary suffix.
    if(m_column_backlog_generation!=m_generation_id){m_load_backlog=true;return;}

    if (inflight >= cap) {
        m_load_backlog = m_column_load_backlog_cursor < m_column_load_backlog.size();
        return;
    }

    const auto limits=Chunk_Residency::Admission::limits(m_mesh_work_budget.pressure(),cap,m_stream_forecast);
    ChunkLoadScanBudget cpuBudget(cap - inflight,limits.cpu_scan);
    // Columns are ordered by lane. With only reserved slots left, avoid
    // repeatedly opening the region until work completes or the route changes.
    if(m_column_load_backlog_cursor<m_column_load_backlog.size() &&
       !limits.slots(m_column_load_backlog[m_column_load_backlog_cursor].priority,cap-inflight)){
        m_load_backlog=true;
        return;
    }
    const auto gpu_region=m_vulkan_primary
        ? (m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder))
        : std::shared_ptr<Region_File>{};
    bool surfacePumped=false,fairVisual=false;
    while (m_column_load_backlog_cursor < m_column_load_backlog.size() &&
           cpuBudget.available()) {
        auto& column = m_column_load_backlog[m_column_load_backlog_cursor];
        std::array<Chunk_Job,Config::world_height_chunks> storage;
        size_t count=0;
        auto allowed=limits.slots(column.priority,cpuBudget.remainingCpuSlots());
        if(!allowed)break; // Keep the unsubmitted suffix intact.
        // Never enter this lane ahead of a collision/dependency deadline. For
        // background work retain at least one ordinary admission per four
        // when capacity is available. Both share the visual priority bucket
        // so ordinary fair work cannot be leapfrogged by later surface hints.
        if(surfaceCpu&&!surfacePumped&&column.priority>=Chunk_Residency::Forecast::background){
            surfacePumped=true;
            const size_t fair=allowed==1?size_t((++m_cpu_surface_probe_counter%4)==0):std::max<size_t>(1,allowed/4);
            const size_t quota=std::min<size_t>(8,allowed-fair);
            size_t submitted=0,probes=0;
            Chunk_Residency::Surface_Lane::Candidate hint;
            const auto levels=Chunk_Residency::levels(min_cy,max_cy);
            while(submitted<quota && probes<32 && cpuBudget.available() && m_surface_lane->peek(levels,hint)){
                ++probes;
                const glm::ivec3 p{hint.x,hint.y,hint.z};
                const int normal=chunk_job_priority(p.x,p.y,p.z);
                if(normal<Chunk_Residency::Forecast::background || !is_chunk_wanted(p) ||
                   m_chunks.contains(p.x,p.y,p.z)||m_requested_chunks.contains(p.x,p.y,p.z)||
                   exact_visual_background(p.x,p.y,p.z)||deferred_interior(p.x,p.y,p.z)||cpu_generation_excluded(p)||gpu_generation_candidate(p)){
                    m_surface_lane->consume();cpuBudget.consume(1,0);continue;
                }
                Chunk_Job job{p,m_generation_id,Chunk_Residency::visual_priority(normal,true)};
                job.visual_priority=true;job.surface_sample=exact_visual_enabled()&&exact_visual_far(p);
                if(!enqueue_chunk_column_load(p.x,p.z,std::span<const Chunk_Job>(&job,1)))break;
                m_surface_lane->consume();cpuBudget.consume(1,1);++submitted;
                if(Mesh_Trace::on())Mesh_Trace::point("org_cpu_surface_offer",p);
            }
            fairVisual=submitted!=0||(allowed==1&&fair==1&&m_cpu_surface_probe_counter>1);
            if(!cpuBudget.available())break;
            allowed=limits.slots(column.priority,cpuBudget.remainingCpuSlots());
            if(!allowed)break;
        }
        const auto selected=column.preview(std::min(allowed,cpuBudget.take(std::popcount(column.pending))),
            [&](int y){return chunk_job_priority(column.chunk_x,y,column.chunk_z);},
            [&](int y,int priority){
                Chunk_Job job{{column.chunk_x,y,column.chunk_z},m_generation_id,priority};
                if(exact_visual_enabled()&&surfaceCpu&&m_surface_lane&&exact_visual_far({column.chunk_x,y,column.chunk_z}))
                    if(const auto mask=m_surface_lane->priority_mask({column.chunk_x,column.chunk_z});mask&&(*mask&Chunk_Residency::layer(y)))
                        job.surface_sample=true;
                if(fairVisual&&priority>=Chunk_Residency::Forecast::background){
                    job.visual_priority=true;job.priority=Chunk_Residency::visual_priority(priority,true);
                    fairVisual=false;
                }
                storage[count++]=std::move(job);
            });
        const size_t consumed=count;
        auto committed=selected;
        size_t admitted=0;
        for (size_t i=0;i<count;++i) {
            const auto& job = storage[i];
            const auto& p = job.position;
            // Independent surface admission can consume a coordinate that is
            // still present in the compact ordinary suffix. Do not charge it
            // a second CPU slot; the normal commit still consumes its mask.
            if(m_chunks.contains(p.x,p.y,p.z)||m_requested_chunks.contains(p.x,p.y,p.z)||
               exact_visual_background(p.x,p.y,p.z)||deferred_interior(p.x,p.y,p.z)||cpu_generation_excluded(p))continue;
            if(surfaceCpu&&try_defer_interior(p))continue;
            const bool gpu_ring = gpu_generation_candidate(p);
            if (!gpu_ring) {
                storage[admitted++]=job;
                continue;
            }
            // Authored modern saves already require CPU residency; neither a
            // pending legacy scan nor an unavailable region can authorize GPU.
            if (!gpu_region ||
                (m_chunk_io->try_has_saved(gpu_region,Region_File::Key{p.x,p.y,p.z}) &&
                 !m_chunk_io->try_confirm_recovery_snapshot(gpu_region,{p.x,p.y,p.z}))) {
                storage[admitted++]=job;
                continue;
            }
            // Legacy saves always stay on the ordinary CPU path, even if a
            // modern procedural recovery record exists at the same coordinate.
            const auto legacy=m_legacy_index.presence({p.x,p.y,p.z});
            if (legacy==Chunk_Residency::Legacy_Index::Presence::Pending) {
                committed &= ~Chunk_Residency::layer(p.y); // do not lose the unclassified request
                continue;
            }
            if (legacy!=Chunk_Residency::Legacy_Index::Presence::Absent) {
                storage[admitted++]=job; // unknown/unavailable stays on the ordinary CPU path
                continue;
            }
            // A confirmed procedural recovery record or never-saved far
            // section is handled by the independently budgeted GPU producer.
            // Unmodified far sections are handled by pump_gpu_visual_streaming()
            // regardless of the CPU inflight cap. Never block the CPU loader
            // behind a saturated GPU preparation queue.
            continue;
        }
        if (consumed == 0) break;
        const std::span<const Chunk_Job> cpu_batch(storage.data(),admitted);
        if (!cpu_batch.empty() && !enqueue_chunk_column_load(column.chunk_x,column.chunk_z,cpu_batch)) break;
        column.commit(committed);
        // Charge scan effort, retaining any unclassified bits for the next pass.
        cpuBudget.consume(consumed, cpu_batch.size());
        if (!column.pending) ++m_column_load_backlog_cursor;
        else if(!committed)break; // no spin while background index is pending
    }

    m_load_backlog = m_column_load_backlog_cursor < m_column_load_backlog.size();
    if (!m_load_backlog) {
        m_column_load_backlog.clear();
        m_column_load_backlog_cursor = 0;
    }
}

void Chunk_Manager::unload_distant(int center_cx, int center_cz, int max_distance) {
    OC_ZONE("ChunkMgr::unload_distant");
    // Limit selection work as well as actual evictions. Only the world owner
    // touches residency. Arrivals append; successful unload swaps the last
    // key into the cursor, which the scanner then checks before advancing.
    const bool grace=m_mesh_work_budget.memory_pressure()==0;
    const int keep_y=std::max(m_vertical_half,m_vertical_normal)+int(grace);
    const bool gpuProducerAvailable=bool(m_gpu_generation_producer) && m_vulkan_primary &&
        m_promotion_tracking_safe && m_promotion_storage_bound;
    const Chunk_Retirement_Scan::Window window{
        {center_cx,m_player_chunk_y,center_cz,max_distance,keep_y,m_vertical_half,m_gpu_generation_cpu_radius,int(grace)},
        gpuProducerAvailable?m_gpu_generation_producer.get():nullptr
    };
    std::optional<std::shared_ptr<Region_File>> region;
    const bool large=m_chunks.size()>20000;
    using Visit=Chunk_Retirement_Scan::Visit;
    using Reason=Chunk_Residency::Retention;
    std::array<size_t,size_t(Reason::Count)> reasons{};
    const auto result=m_retirement_scan.run(window,large?2048u:768u,large?192u:32u,
        [this]{return m_chunks.size();},[&](std::size_t index){
            const auto [key,chunk]=m_chunks.resident_at(index);
            const auto dx=Gpu_World_Streaming::axisDistance(key.x,center_cx);
            const auto dz=Gpu_World_Streaming::axisDistance(key.z,center_cz);
            const auto dy=Gpu_World_Streaming::axisDistance(key.y,m_player_chunk_y);
            const bool within=dx<=max_distance && dz<=max_distance && dy<=keep_y;
            Reason reason=Chunk_Residency::retention_policy(within,dy,m_vertical_half,
                gpuProducerAvailable&&gpu_generation_candidate(key),chunk->is_modified(),
                std::max(dx,dz),m_gpu_generation_cpu_radius,grace);
            if(reason==Reason::CheckStorage){
                // Unknown storage or a legacy record is never proof of absence.
                if(!region)region=m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder);
                if(!*region)reason=Reason::StorageUnknown;
                else {
                    const bool saved=m_chunk_io->try_has_saved(*region,{key.x,key.y,key.z});
                    const auto legacy=m_legacy_index.presence({key.x,key.y,key.z});
                    using Presence=Chunk_Residency::Legacy_Index::Presence;
                    reason=Chunk_Residency::storage_retention(true,saved,
                        legacy==Presence::Absent||legacy==Presence::Present,legacy==Presence::Present);
                }
            }
            if(reason!=Reason::Retire){++reasons[size_t(reason)];return Visit::Keep;}
            const auto outcome=unload_chunk(key.x,key.y,key.z);
            ++reasons[size_t(outcome)];
            if(outcome!=Reason::Removed)return Visit::Deferred;
            m_gpu_cpu_handoff_dirty|=within;
            return Visit::Removed;
        });
    m_unload_backlog=result.more;
    if(Mesh_Trace::on()){
        const auto n=[&](Reason r){return reasons[size_t(r)];};
        Mesh_Trace::event("org_keep",n(Reason::Window),n(Reason::VerticalGrace),n(Reason::GuardGrace),
            n(Reason::Authored),n(Reason::ModernSaved)+n(Reason::LegacySaved),n(Reason::StorageUnknown));
        Mesh_Trace::event("org_retire",n(Reason::Removed),n(Reason::Arrival),n(Reason::PairEdit),
            n(Reason::SaveBackpressure),n(Reason::AllocationFailure),result.more);
    }
    OC_PLOT("Retirement probe count",static_cast<int64_t>(result.visited));
    // Once the stale CPU outer ring is drained, rebuild *once* to let GPU
    // claim missing positions. Rebuilding a 48-chunk square on each of hundreds
    // of per-frame retire batches would be extremely expensive.
    if(m_gpu_cpu_handoff_dirty && !m_unload_backlog){
        m_column_backlog_generation=0;
        m_load_backlog=true;
        m_gpu_cpu_handoff_dirty=false;
    }
}

void Chunk_Manager::refresh_host_work_budget() {
#if defined(__linux__)
    Host_Memory_Sampler::Sample sample;
    if(auto* lane=process_host_sampler()){
        const auto ready=lane->latest();
        if(!ready||ready->published<=m_next_memory_sample)return;
        sample=*ready;
        m_next_memory_sample=sample.published; // once per manager per published observation
    }else{
        const auto now=std::chrono::steady_clock::now();
        if(now<m_next_memory_sample)return;
        m_next_memory_sample=now+std::chrono::seconds(1);
        sample=read_host_memory(); // rare thread failure or explicit rollback
    }
    if(sample.valid()){
        const auto oldMemoryPressure=m_mesh_work_budget.memory_pressure();
        m_mesh_work_budget.observe_memory(sample.total,sample.available);
        if(!oldMemoryPressure&&m_mesh_work_budget.memory_pressure())m_unload_backlog=true;
        m_request_budget.observe_available(sample.total,sample.available);
    }
    if(Mesh_Trace::on())Orgasm_Trace::host(m_mesh_work_budget.pressure(),max_inflight_chunks(),
        m_requested_chunks.size(),sample.available,sample.total);
    if(Mesh_Trace::on())Mesh_Trace::event("org_request_bytes",m_request_budget.reserved(),m_request_budget.limit(),m_requested_chunks.size());
    if (m_mesh_work_budget.emergency_memory() && !capture_active()) {
        // Only discard unsubmitted coordinate worklists. Accepted jobs, claims,
        // credits, and resident chunks retain their ownership and completion path.
        std::vector<Chunk_Residency::Column>{}.swap(m_column_load_backlog);
        m_gpu_visual_backlog.release();
        m_column_load_backlog_cursor = 0;
        m_gpu_visual_cursor = m_gpu_visual_fair_cursor = 0;
        m_column_backlog_generation = m_gpu_visual_generation = 0;
        m_load_backlog = true; // rebuild both windows once memory recovers
        // Do not evict the inputs of accepted CPU generation jobs that may
        // still be waiting for their region preparation to complete.
        if (m_world_generator && m_requested_chunks.empty()) {
            const auto released = m_world_generator->release_unused_generation_regions();
            OC_PLOT("Emergency released generation regions", released);
        }
    }
#else
    const auto now=std::chrono::steady_clock::now();
    if(now<m_next_memory_sample)return;
    m_next_memory_sample=now+std::chrono::seconds(1);
#endif
    OC_PLOT("CPU streaming pressure", m_mesh_work_budget.pressure());
}

void Chunk_Manager::advance_cold_light_compaction(){
    // Idle maintenance only: never steal the owner's urgent arrival, edit,
    // or active propagation budget. Resident light values/revisions stay exact.
    if(capture_active()||m_load_backlog||!m_requested_chunks.empty()||m_chunk_arrival.pending()||
       m_mesh_work_budget.pressure()!=0||!m_light_system.stable_for_cold_compaction())return;
    const auto begin=std::chrono::steady_clock::now();
    if(begin<m_cold_light_next)return;
    size_t visited=0,reclaimed=0,converted=0;
    while(m_cold_light_cursor<m_chunks.size()&&visited<8){
        const auto [key,chunk]=m_chunks.resident_at(m_cold_light_cursor++);
        ++visited;
        // Keep the immediate interaction region on the hot edit representation.
        if(Gpu_World_Streaming::axisDistance(key.x,m_player_chunk.x)<=1&&
           Gpu_World_Streaming::axisDistance(key.z,m_player_chunk.y)<=1&&
           Gpu_World_Streaming::axisDistance(key.y,m_player_chunk_y)<=1)continue;
        try{if(auto* resident=m_chunks.find(key.x,key.y,key.z)){const size_t saved=resident->compact_cold_light();reclaimed+=saved;converted+=saved!=0;}}
        catch(const std::bad_alloc&){break;}
        if(std::chrono::steady_clock::now()-begin>=std::chrono::microseconds(500))break;
    }
    if(reclaimed&&Mesh_Trace::on())Mesh_Trace::event("org_cold_light",visited,converted,reclaimed,
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count());
    if(m_cold_light_cursor>=m_chunks.size()){
        m_cold_light_cursor=0;m_cold_light_next=begin+std::chrono::seconds(5);
    }
}

void Chunk_Manager::advance_memory_census(){
    static const bool enabled=std::getenv("OPTICRAFT_MEMORY_TRACE")!=nullptr;
    if(!enabled||!Mesh_Trace::on())return;
    const auto now=std::chrono::steady_clock::now();
    if(!m_memory_census_active){
        if(now<m_memory_census_next)return;
        m_memory_census_next=now+std::chrono::seconds(5);
        try{if(!m_resident_census)m_resident_census=std::make_unique<Chunk_Residency::ResidentCensus<>>();}
        catch(const std::bad_alloc&){return;}
        m_resident_census->reset();
        m_memory_census_cursor=0;m_memory_census_target=m_chunks.size();
        m_memory_census_epoch=m_chunk_set_epoch;m_memory_census_dirty=Chunk::dirty_event_count();
        m_memory_census_start=now;m_memory_census_active=true;
    }
    // Never enumerate thousands of chunks at once. Rapid movement can change
    // the roster during a census, so mark it rolling rather than pretending
    // it is an atomic snapshot or using it as a hard eviction threshold.
    if(m_chunk_set_epoch!=m_memory_census_epoch||Chunk::dirty_event_count()!=m_memory_census_dirty)
        m_resident_census->unstable=true;
    const size_t end=std::min({m_memory_census_target,m_chunks.size(),m_memory_census_cursor+256});
    while(m_memory_census_cursor<end){
        const auto [key,chunk]=m_chunks.resident_at(m_memory_census_cursor++);
        m_resident_census->add(chunk->resident_memory());
    }
    if(m_memory_census_cursor<std::min(m_memory_census_target,m_chunks.size()))return;
    const auto& m=*m_resident_census;
    const auto b=[&](Chunk_Residency::HeapKind k){return m.bytes[size_t(k)];};
    using H=Chunk_Residency::HeapKind;
    Mesh_Trace::event("org_resident_heap",b(H::Blocks),b(H::Light),b(H::Height),b(H::Mesh),b(H::Proof),m.unclassified);
    Mesh_Trace::event("org_resident_pool",m_chunk_pool->reserved_bytes(),m_chunk_pool->occupied_bytes(),
        m.records,m_chunks.size(),!m.unstable&&m.records==m_chunks.size()&&!m.unclassified,
        std::chrono::duration_cast<std::chrono::milliseconds>(now-m_memory_census_start).count());
    if(const auto pages=m_chunk_pool->resident_page_bytes())Mesh_Trace::event("org_pool_pages",*pages,m_chunk_pool->reserved_bytes(),m_chunk_pool->occupied_bytes(),m_chunk_pool->capacity(),m_chunk_pool->in_use());
    Mesh_Trace::event("org_resident_shared",m.unique,m.duplicates,m.unclassified,m.unstable);
    Mesh_Trace::event("org_fluid_queue",m_fluids.pending_count(),m_fluids.frost_pending(),
        m_fluids.queue_sections(),m_fluids.queue_bytes());
    if(const auto* generator=world_generator())generator->trace_generation_cache_usage();
    m_memory_census_active=false;
}

void Chunk_Manager::update_player_position(float player_x,float player_y,float player_z,float body_height) {
    OC_ZONE("ChunkMgr::update_player_position");
    refresh_host_work_budget();
    // Measure completed owner work, not elapsed time between calls or FPS.
    // Capture intentionally has separate timing goals, but still obeys RAM limits.
    struct OwnerSample {
        Mesh_Work_Budget& budget;
        bool enabled;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        ~OwnerSample() { if (enabled) budget.observe_owner_ms(std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count()); }
    } sample{m_mesh_work_budget, !capture_active()};
    advance_memory_census();
    collect_work_receipts();
    (void)resume_pair_edit();
    drain_gpu_generation_stop();
    drain_deferred_gpu_claim_cancels();
    drain_gpu_chunk_promotion_cancels();
    drain_retired_gpu_chunk_releases();
    // Пока идёт захват области, загрузкой управляет pump_capture_region().
    if (capture_active()) {clear_deferred_interior();clear_exact_visual();clear_surface_previews();drain_gpu_claim_publications();drain_gpu_promotion_requests();drain_gpu_promotion_commits();drain_gpu_persistence_regions();return;}

    // Скорость игрока: разность позиций за кадр, сглаженная. Длинная пауза (окно неактивно,
    // телепорт) сбрасывает скорость, чтобы не выстрелить огромным вектором.
    const auto now = std::chrono::steady_clock::now();
    const glm::vec3 pos{player_x, player_y, player_z};
    if (m_has_last_pos) {
        const float dt = std::chrono::duration<float>(now - m_last_pos_time).count();
        if (dt > 1e-4f) {
            const glm::vec3 raw = (pos - m_last_player_pos) / dt;
            switch (Chunk_Residency::motion(glm::dot(raw,raw),glm::dot(raw,m_player_velocity),dt)) {
                case Chunk_Residency::Motion::reset: m_player_velocity=glm::vec3(0.0f); break;
                case Chunk_Residency::Motion::snap: m_player_velocity=raw; break;
                case Chunk_Residency::Motion::smooth: m_player_velocity=glm::mix(m_player_velocity,raw,0.3f); break;
            }
        }
    }
    m_last_player_pos = pos;
    m_last_pos_time = now;
    m_has_last_pos = true;

    if(m_legacy_plan_pending && m_legacy_index.settled()){
        m_unload_backlog=true; // previously unknown sources can now be reconsidered
        m_legacy_plan_pending=false;
        m_column_backlog_generation=0;
        m_load_backlog=true;
        m_next_gpu_visual_retry={};
    }
    flush_urgent_mesh_rebuilds();
    collect_finished_chunks();
    collect_finished_mesh_jobs();

    const int player_cx = static_cast<int>(std::floor(player_x / Config::chunk_size));
    const int player_cz = static_cast<int>(std::floor(player_z / Config::chunk_size));
    const int player_cy = static_cast<int>(std::floor(player_y / Config::chunk_height));

    if(m_vulkan_primary&&Chunk_Residency::far_horizon_enabled()&&m_world_generator&&
       m_world_generator->get_dimension_id()==Dimension_Id::Overworld&&m_world_generator->get_dimension().terrain==Terrain_Mode::Noise){
        try{
            const bool firstHorizon=!m_far_horizon;
            if(firstHorizon)m_far_horizon=std::make_unique<Chunk_Residency::Far_Horizon_Lane>();
            auto loadingMesh=firstHorizon?std::move(m_far_loading_mesh_sink):Chunk_Residency::Far_Loading_Mesh_Sink{};
            const auto before=m_far_horizon->snapshot();
            const auto pressure=m_mesh_work_budget.memory_pressure();
            const bool adaptive=Chunk_Residency::far_adaptive_detail_enabled();
            const auto fineDemand=adaptive?m_far_horizon->adaptive_demand(player_x,player_z,now,pressure):Chunk_Residency::Far_Fine_Demand{};
            const auto lead=adaptive&&pressure<2?m_far_horizon->coarse_lead():std::pair{0,0};
            m_far_horizon->update(player_cx,player_cz,[gen=world_generator_snapshot(),before,owner=m_chunk_lookup_identity,generation=m_generation_id,lead,player_cx,player_cz,loadingMesh=std::move(loadingMesh)](int cx,int cz,std::stop_token stop){
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_coarse_request",player_cx,player_cz,cx,cz,lead.first,lead.second);
                const auto begin=std::chrono::steady_clock::now();
                const bool detailed=Chunk_Residency::far_voxels_enabled()&&[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VOXEL_DETAIL");return !v||v[0]!='0';
                }();
                const auto height=[&](int x,int z){return gen->get_height(x,z);};
                const auto material=[&](int x,int z){
                        if(detailed)return uint16_t(gen->surface_visual_sample(x,z,32).second);
                        switch(gen->surface_biome_id(x,z)){
                            case Biome_Id::Desert:case Biome_Id::Cold_Desert:return uint16_t(Block_Types::Sand);
                            case Biome_Id::Badlands:return uint16_t(Block_Types::Red_Sand);
                            case Biome_Id::Ice_Fields:case Biome_Id::Tundra:case Biome_Id::Snowy_Taiga:return uint16_t(Block_Types::Snow_Block);
                            case Biome_Id::Stone_Desert:return uint16_t(Block_Types::Stone);
                            default:return uint16_t(Block_Types::Grass);
                        }
                    };
                const bool hydro=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_HYDROLOGY");return !v||v[0]!='0';}();
                // Bounded inner visual ring. The 500x500 coarse outline never
                // waits for hundreds of distant watersheds or game chunks.
                const auto detail=[&](int x,int z,int footprint){
                    const auto dx=std::abs(int64_t(x)-int64_t(cx)*Config::chunk_size),
                               dz=std::abs(int64_t(z)-int64_t(cz)*Config::chunk_size);
                    return hydro&&std::max(dx,dz)<16*Config::chunk_size?
                        gen->surface_visual_hydro_sample(x,z,footprint):gen->surface_visual_sample(x,z,footprint);
                };
                const bool trees=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_TREES");return !v||v[0]!='0';
                }();
                const auto tree=[&](int x,int z,int step)->std::optional<Chunk_Residency::Far_Horizon_Tree>{
                    if(!trees)return {};
                    auto v=gen->surface_visual_tree(x,z,step);if(!v)return {};
                    return Chunk_Residency::Far_Horizon_Tree{(*v)[0],(*v)[1],(*v)[2],uint8_t((*v)[3]),uint8_t((*v)[4])};
                };
                const auto sky=[&](int x,int z,int half,std::stop_token token){
                    auto prior=before&&before->coarseOwner==owner&&before->coarseGeneration==generation?before->sky:nullptr;
                    return gen->surface_visual_sky(x,z,half,token,std::move(prior));
                };
                const auto settlements=[&](int x,int z,int half,std::stop_token token){
                    const auto start=std::chrono::steady_clock::now();
                    auto result=gen->surface_visual_settlements(x,z,half,token);
                    if(result&&Mesh_Trace::on())Mesh_Trace::event("org_far_settlement_samples",result->sites,result->buildings,result->patches.size(),
                        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count(),x,z);
                    return result;
                };
                static const bool reuseDetailMaterial=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_FAST_CELL_MATERIAL");return !v||v[0]!='0';
                }();
                auto f=detailed?Chunk_Residency::build_far_horizon(cx,cz,height,material,World_Generator::sea_level(),
                    uint16_t(Block_Types::Water),stop,detail,tree,sky,settlements,reuseDetailMaterial,{before,owner,generation,hydro,trees}):Chunk_Residency::build_far_horizon(cx,cz,height,material,
                    World_Generator::sea_level(),uint16_t(Block_Types::Water),stop);
                if(f&&Mesh_Trace::on())Mesh_Trace::event("org_far_horizon_ready",f->coveredColumns,f->cells.size(),
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count(),cx,cz);
                if(f&&Mesh_Trace::on())Mesh_Trace::event("org_far_tree_samples",f->trees.size(),cx,cz);
                if(f&&Mesh_Trace::on())Mesh_Trace::event("org_far_base_reuse",f->coarseReusedCells,f->coarseReusedSamples,cx,cz);
                if(f&&Mesh_Trace::on())Mesh_Trace::event("org_far_base_tree_reuse",f->baseTreeQueries,f->baseTreeReusedCells,f->baseTreeReusedTrees,cx,cz);
                if(f&&f->sky&&Mesh_Trace::on())Mesh_Trace::event("org_far_sky_samples",f->sky->samples,f->sky->footprints.size(),f->sky->ranges.size(),f->sky->coarsenedTiles,cx,cz);
                if(f&&f->sky&&Mesh_Trace::on())Mesh_Trace::event("org_far_sky_reuse",f->sky->reusedSamples,f->sky->reusedTiles,cx,cz);
                if(f&&loadingMesh&&!stop.stop_requested())try{loadingMesh(f,stop);}catch(...){/* optional visual preparation */}
                return f;
            },pressure<2,lead.first,lead.second);
            // Keep the first full overview available; finer samples are
            // optional work only after the near-window bootstrap completed.
            if(m_far_bootstrap_done)m_far_horizon->refine_once(player_cx,player_cz,
                [gen=world_generator_snapshot(),view=m_surface_view_octant,history=pressure<2](const auto& base,const auto& previous,int centerX,int centerZ,uint32_t budget,std::stop_token stop){
                    const auto start=std::chrono::steady_clock::now();
                    const bool hydro=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_HYDROLOGY");return !v||v[0]!='0';}();
                    // Refined proxy geometry can keep one/two-block heights
                    // while choosing the representative material instead of
                    // enlarging random single-block minority rolls. This is
                    // an immutable coordinate policy, independent of the
                    // recenter position, so reused samples cannot drift.
                    static const bool representativeFine=[]{
                        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_FINE_REPRESENTATIVE");return !v||v[0]!='0';
                    }();
                    auto refined=Chunk_Residency::refine_far_surface(base,centerX,centerZ,[&](int x,int z,int footprint){
                        const auto dx=std::abs(int64_t(x)-int64_t(centerX)*Config::chunk_size),
                                   dz=std::abs(int64_t(z)-int64_t(centerZ)*Config::chunk_size);
                        const int materialFootprint=representativeFine?std::max(4,footprint):footprint;
                        return hydro&&std::max(dx,dz)<16*Config::chunk_size?
                            gen->surface_visual_hydro_sample(x,z,materialFootprint):gen->surface_visual_sample(x,z,materialFootprint);
                    },stop,previous,hydro,budget,[&](int x,int z,int step)->std::optional<Chunk_Residency::Far_Horizon_Tree>{
                        static const bool trees=[]{
                            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_TREES");return !v||v[0]!='0';
                        }();
                        if(!trees)return {};
                        auto v=gen->surface_visual_tree(x,z,step);if(!v)return {};
                        return Chunk_Residency::Far_Horizon_Tree{(*v)[0],(*v)[1],(*v)[2],uint8_t((*v)[3]),uint8_t((*v)[4])};
                    },[&](const auto& settlements,std::stop_token token){
                        const auto start=std::chrono::steady_clock::now();
                        auto result=gen->surface_visual_landmarks(base->centerX,base->centerZ,Chunk_Residency::far_horizon_side/2,settlements,token);
                        if(Mesh_Trace::on()&&result)Mesh_Trace::event("org_far_landmark_samples",result->landmarks,result->patches.size(),
                            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count(),base->centerX,base->centerZ);
                        return result;
                    },[&](int x,int z,std::stop_token token){
                        return gen->surface_visual_entrances(x,z,token);
                    },view,history);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_turn_history",refined->historyReusedSamples,
                        refined->historyStoredSamples,refined->historyBytes,centerX,centerZ,view);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_tree_refinement",refined->extraTrees,refined->treeFreshQueries,
                        refined->treeReusedCells,centerX,centerZ,refined->trees.size());
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_refined_samples",refined->refinedSamples,refined->fineSamples.size(),
                        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count(),centerX,centerZ,refined->reusedSamples);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_refinement_demand",budget,refined->refinedSamples,centerX,centerZ,refined->detailViewOctant,refined->detailViewSensitive);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_relief_refinement",refined->reliefSamples,refined->reliefReusedSamples,centerX,centerZ,budget);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_shore_refinement",refined->shoreSamples,refined->shoreReusedSamples,centerX,centerZ,budget);
                    if(refined&&Mesh_Trace::on()){
                        Mesh_Trace::event("org_far_river_refinement",refined->riverSamples,refined->riverReusedSamples,centerX,centerZ,budget);
                        Mesh_Trace::event("org_far_river_mask",refined->riverSampleQueries,refined->riverReusedQueries,
                            refined->riverSamples-refined->riverSampleQueries,centerX,centerZ,budget);
                    }
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_material_refinement",refined->materialSamples,refined->materialReusedSamples,centerX,centerZ,budget);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_woodland_refinement",refined->woodlandTrees,refined->woodlandFreshQueries,refined->woodlandReusedCells,centerX,centerZ,budget);
                    if(refined&&Mesh_Trace::on())Mesh_Trace::event("org_far_entrance_refinement",refined->entranceCutPatches,refined->entranceFreshTiles,refined->entranceReusedTiles,centerX,centerZ,budget);
                    return refined;
                },fineDemand,m_surface_view_octant);
            if(m_far_bootstrap_done&&m_far_horizon->snapshot()&&Chunk_Residency::far_saved_detail_enabled()){
                if(!m_far_saved_lane)m_far_saved_lane=std::make_unique<Chunk_Residency::Far_Saved_Lane>();
                const auto beforeSaved=m_far_saved_lane->snapshot();
                const auto epoch=m_chunk_io?m_chunk_io->visual_author_epoch():0;
                const int below=Chunk_Residency::far_below_cutoff_at(player_cy,m_load_radius,player_y,m_player_velocity.y,m_deadline_latency.horizon());
                m_far_saved_lane->update(player_cx,player_cz,m_load_radius,epoch,fineDemand.samples>=160000,now,
                    [gen=world_generator_snapshot(),region=m_gpu_persistence_region,cx=player_cx,cy=player_cy,cz=player_cz,near=m_load_radius,below](std::stop_token token){
                        const auto start=std::chrono::steady_clock::now();
                        Chunk_Residency::Far_Saved_Height_Stats heights;
                        auto result=Chunk_Residency::load_far_saved(region,*gen,cx,cy,cz,near,token,below,&heights);
                        if(Mesh_Trace::on()){
                            Mesh_Trace::event("org_far_saved_scan",bool(result),result?result->readSections:0,
                                result?result->records.size():0,std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now()-start).count(),cx,cz);
                            if(result)Mesh_Trace::event("org_far_saved_height_cache",heights.queries,heights.reused,result->readSections,cx,cz);
                        }
                        return result;
                    },below);
                if(auto current=m_far_saved_lane->snapshot();current){
                    using V=Chunk_Residency::Visual_Validation;
                    auto proof=m_chunk_io?m_chunk_io->try_visual_records_mask(m_gpu_persistence_region,current->records,
                        current->authorProof,current->authorProofMask):std::nullopt;
                    uint64_t visible=proof.value_or(0);
                    const auto previousStorage=current->storageRecords;
                    current->storageRecords=visible;
                    for(size_t i=0;i<current->records.size()&&i<64;++i){
                        const auto bit=uint64_t{1}<<i;if(!(visible&bit))continue;
                        const auto& r=current->records[i];
                        if(m_gpu_chunk_claims.contains(glm::ivec3(r.x,r.y,r.z)))visible&=~bit;
                        else if(const auto* chunk=get_chunk(r.x,r.y,r.z);chunk&&chunk->is_modified())visible&=~bit;
                    }
                    const auto status=!proof?V::Busy:visible==Chunk_Residency::visual_record_mask(current->records.size())?V::Match:V::Changed;
                    const auto previous=current->visibleRecords.exchange(visible,std::memory_order_acq_rel);
                    if((previousStorage!=current->storageRecords||previous!=visible)&&Mesh_Trace::on())
                        Mesh_Trace::event("org_far_saved_validity",std::popcount(current->storageRecords),
                            std::popcount(visible),current->records.size(),int64_t(current->storageRecords),int64_t(visible));
                    if(previous!=visible&&Mesh_Trace::on()){
                        Mesh_Trace::event("org_far_saved_gate",visible!=0,current->sections.size(),int(status));
                        Mesh_Trace::event("org_far_saved_record_mask",std::popcount(visible),current->records.size(),int64_t(visible),int64_t(previous));
                    }
                    if(current!=beforeSaved&&Mesh_Trace::on())Mesh_Trace::event("org_far_saved_source",current->readSections,current->sections.size(),current->boxes,current->omitted);
                }
            }
            if(auto after=m_far_horizon->snapshot();after&&after!=before&&Mesh_Trace::on()){
                Mesh_Trace::event("org_far_horizon_publish",after->coveredColumns,after->cells.size(),player_cx,player_cz);
                if(after->carriedSamples)Mesh_Trace::event("org_far_recenter_carry",after->carriedCells,after->carriedSamples,
                    after->centerX,after->centerZ,after->detailCenterX,after->detailCenterZ);
            }
        }catch(...){m_far_saved_lane.reset();m_far_horizon.reset();}
    }
    // Bootstrap a bounded near-window proof sweep before leaving the loading
    // screen. Unknown/saved columns remain excluded, never guessed.
    if(m_far_horizon&&m_far_horizon->snapshot()&&!m_far_bootstrap_done&&m_gpu_persistence_region){
        const int r=std::min(32,m_load_radius);
        if(m_far_bootstrap_radius!=r||m_far_bootstrap_x!=player_cx||m_far_bootstrap_z!=player_cz){
            m_far_bootstrap_radius=r;m_far_bootstrap_x=player_cx;m_far_bootstrap_z=player_cz;
            m_far_bootstrap_cursor=0;m_far_bootstrap_start=std::chrono::steady_clock::now();
        }
        const Chunk_Residency::Surface_Columns cols{player_cx,player_cz,r};
        const auto begin=std::chrono::steady_clock::now();
        size_t confirmed=0,visited=0;
        while(m_far_bootstrap_cursor<cols.size()&&visited<256){
            if(visited&&std::chrono::steady_clock::now()-begin>=std::chrono::milliseconds(1))break;
            const auto [x,z]=cols.at(m_far_bootstrap_cursor++);++visited;
            confirmed+=try_authorize_surface_column(x,z);
        }
        if(m_far_bootstrap_cursor>=cols.size()||std::chrono::steady_clock::now()-m_far_bootstrap_start>std::chrono::seconds(2))
            m_far_bootstrap_done=true;
        if(visited&&Mesh_Trace::on())Mesh_Trace::event("org_far_bootstrap",visited,confirmed,m_far_bootstrap_cursor,cols.size(),m_far_bootstrap_done);
    }
    // After the first loading sweep, a teleport or fast crossing must also
    // request visual proof for the newly protected ring. This does not admit
    // chunks and never guesses authority for saved/unknown coordinates.
    if(Chunk_Residency::far_continuous_enabled()&&m_far_horizon&&m_far_horizon->snapshot()&&
       m_far_bootstrap_done&&m_gpu_persistence_region){
        const int r=std::min(m_load_radius,Chunk_Residency::far_horizon_protected_radius);
        if(m_far_bootstrap_x!=player_cx||m_far_bootstrap_z!=player_cz||m_far_bootstrap_radius!=r){
            m_far_bootstrap_x=player_cx;m_far_bootstrap_z=player_cz;m_far_bootstrap_radius=r;
            m_far_bootstrap_cursor=0;m_far_bootstrap_start=std::chrono::steady_clock::now();
        }
        if(m_far_bootstrap_radius==r){
            const Chunk_Residency::Surface_Columns cols{player_cx,player_cz,r};
            const auto start=std::chrono::steady_clock::now();
            // A try-lock failure is not a negative disk proof. Revisit only
            // still-unverified protected columns after a bounded quiet time.
            // Never turn an unknown or authored column into visual authority.
            if(m_far_bootstrap_cursor>=cols.size()&&start-m_far_bootstrap_start>=std::chrono::milliseconds(250)){
                m_far_bootstrap_cursor=0;m_far_bootstrap_start=start;
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_protected_retry",player_cx,player_cz,cols.size());
            }
            size_t visited=0,confirmed=0,probes=0;
            while(m_far_bootstrap_cursor<cols.size()&&visited<16){
                if(visited&&std::chrono::steady_clock::now()-start>=std::chrono::milliseconds(1))break;
                const auto [x,z]=cols.at(m_far_bootstrap_cursor++);++visited;
                if(m_surface_verified_columns.contains(x,0,z)||m_surface_refined_columns.contains(x,0,z))continue;
                ++probes;confirmed+=try_authorize_surface_column(x,z);
            }
            if(visited&&m_far_bootstrap_cursor>=cols.size())m_far_bootstrap_start=std::chrono::steady_clock::now();
            if(probes&&Mesh_Trace::on())Mesh_Trace::event("org_far_protected_refresh",visited,confirmed,m_far_bootstrap_cursor,cols.size(),player_cx,player_cz);
        }
    }
    m_far_fluid_visual_holds.recenter(player_cx,player_cz);
    m_gpu_player_x.store(player_cx, std::memory_order_relaxed);
    m_gpu_player_z.store(player_cz, std::memory_order_relaxed);
    const bool horizontal_changed = player_cx != m_player_chunk.x || player_cz != m_player_chunk.y;
    const bool vertical_changed = player_cy != m_player_chunk_y;
    const bool window_changed = update_vertical_window();
    const auto local=[](float p,int c,int size){return float(double(p)-double(c)*size);};
    const auto next=Chunk_Residency::Forecast::body(
        m_player_velocity.x,m_player_velocity.y,m_player_velocity.z,
        local(player_x,player_cx,Config::chunk_size),local(player_y,player_cy,Config::chunk_height),
        local(player_z,player_cz,Config::chunk_size),Config::player_width,body_height,m_deadline_latency.horizon());
    const bool direction_changed=next.changed_direction(m_stream_forecast);
    const bool horizon_changed=std::abs(next.lookahead-m_stream_forecast.lookahead)>.10f;
    const bool reorient=(direction_changed||next.shifted_body(m_stream_forecast)) &&
        now-m_last_mesh_reprioritize_time>=std::chrono::milliseconds(50);
    if (horizontal_changed || vertical_changed || window_changed || reorient) {
        m_stream_forecast=next;
        if(Mesh_Trace::on())Mesh_Trace::event("org_lead",std::lround(next.lookahead*1000.f),
            std::lround(m_deadline_latency.p95(Chunk_Residency::Pipeline_Path::DiskSelected)*1000.f),
            std::lround(m_deadline_latency.p95(Chunk_Residency::Pipeline_Path::GenerationSelected)*1000.f),
            std::lround(m_deadline_latency.p99(Chunk_Residency::Pipeline_Path::DiskSelected)*1000.f),
            std::lround(m_deadline_latency.p99(Chunk_Residency::Pipeline_Path::GenerationSelected)*1000.f));
    }
    if (!horizontal_changed && !vertical_changed && !window_changed) {
        const auto beforeWake=m_column_load_backlog.size();
        refresh_exact_visual();
        if(!reorient&&m_column_load_backlog.size()!=beforeWake)reprioritize_unsent_columns();
        if(reorient)refresh_deferred_interior();
        if (reorient) {
            // Preserve the coordinate plan and accepted work; only rescore
            // unissued masks, including newly reactivated visual/interior work.
            reprioritize_unsent_columns();
            // A reversal or a substantially changed measured lead refocuses
            // the independent GPU visual plan without discarding any claim.
            // Keep the fair cursor by coordinate and restart only the near scan.
            if((direction_changed||horizon_changed) && !m_gpu_visual_backlog.empty() &&
               m_gpu_visual_generation==m_generation_id){
                const bool hadFair=m_gpu_visual_fair_cursor<m_gpu_visual_backlog.size();
                const glm::ivec3 fair=hadFair?m_gpu_visual_backlog.at(m_gpu_visual_fair_cursor,true):glm::ivec3{};
                const auto fallback=GpuVisualScanPolicy::clampCursor(m_gpu_visual_fair_cursor,m_gpu_visual_backlog.size());
                m_gpu_visual_backlog.refocus(next);
                if(m_surface_lane)m_surface_lane->restart();
                m_gpu_visual_cursor=0;
                m_gpu_visual_fair_cursor=hadFair?m_gpu_visual_backlog.relocate(fair,fallback):fallback;
                m_next_gpu_visual_retry={};
            }
            reprioritize_pending_jobs();
            prewarm_generation_regions_near_player();
            m_last_mesh_reprioritize_time=now;
        }
        if (m_pending_jobs.reprioritize_pending()) reprioritize_pending_jobs();
        if (m_pending_mesh_jobs.reprioritize_pending()) reprioritize_pending_meshes();
        if (m_completed_mesh_jobs.reprioritize_pending()) reprioritize_completed_meshes();
        drain_gpu_claim_publications();
        drain_gpu_promotion_requests();
        drain_gpu_promotion_commits();
        drain_gpu_persistence_regions();
        if (m_unload_backlog) unload_distant(m_player_chunk.x, m_player_chunk.y, m_load_radius);
        // Очередь могла освободиться: доливаем то, что не влезло при прошлом запросе.
        if (m_load_backlog && m_requested_chunks.size() < max_inflight_chunks()) {
            load_around(m_player_chunk.x, m_player_chunk.y);
        }
        const bool prepare=(autosave_preflight_enabled()||(dirty_save_hints_enabled()&&!m_work_snapshot_hints.empty()))&&m_autosave_preparing.load(std::memory_order_relaxed);
        if(prepare&&std::chrono::steady_clock::now()-sample.start<std::chrono::milliseconds(4))advance_work_snapshots();
        pump_gpu_visual_streaming();
        update_surface_previews();
        rebuild_dirty_chunks();
        advance_deferred_interior();
        advance_cold_light_compaction();
        if(!prepare&&std::chrono::steady_clock::now()-sample.start<std::chrono::milliseconds(4))advance_work_snapshots();
        return;
    }

    { OC_ZONE("Streaming::player chunk changed");
    if(horizontal_changed && Mesh_Trace::on())Mesh_Trace::event("center",player_cx,player_cy,player_cz);
    m_player_chunk = {player_cx, player_cz};
    m_player_chunk_y = player_cy;
    refresh_exact_visual();
    refresh_deferred_interior();
    m_gpu_world_window_view.publish(gpu_world_window_owner());
    prune_gpu_generation_claims();
    // Validate against the NEW window, not the previous camera position.
    drain_gpu_claim_publications();
    for(auto& p:m_promotions) if(p.ticket && !is_chunk_wanted(p.position))
        cancel_gpu_chunk_promotion(p.ticket);
    drain_gpu_promotion_requests();
    drain_gpu_promotion_commits();
    drain_gpu_persistence_regions();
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
    const bool prepare=(autosave_preflight_enabled()||(dirty_save_hints_enabled()&&!m_work_snapshot_hints.empty()))&&m_autosave_preparing.load(std::memory_order_relaxed);
    if(prepare&&std::chrono::steady_clock::now()-sample.start<std::chrono::milliseconds(4))advance_work_snapshots();
    pump_gpu_visual_streaming();
    update_surface_previews();
    rebuild_dirty_chunks();
    if(!prepare&&std::chrono::steady_clock::now()-sample.start<std::chrono::milliseconds(4))advance_work_snapshots();
    }
}

// Both worker arrivals and GPU promotion use the same registration path.
bool Chunk_Manager::register_arrived_chunk(Chunk_Result& result) {
    // No secondary state is changed before table publication. Do not replace an
    // existing authority or overwrite the fixed recovery slot.
    if (m_chunk_arrival.pending() || !result.chunk ||
        m_chunks.contains(result.position.x,result.position.y,result.position.z)) return false;
    result.chunk->set_chunk_manager(this);
    result.chunk->set_texture_atlas(m_texture_atlas);
    Chunk* const arrived = result.chunk.get();
    {
        OC_ZONE("apply: insert chunk into table");
        m_chunks.insert_or_assign(result.position.x, result.position.y,
                                  result.position.z, std::move(result.chunk));
    }
    // Authority is reserved, but the new chunk is not publicly resident yet.
    // No visible epoch change until the last secondary stage succeeds.
    const bool diskRoute=result.timing.path==Chunk_Residency::Pipeline_Path::DiskSelected;
    const bool loaded=arrival_provenance_enabled()?result.from_storage:diskRoute;
    if(Mesh_Trace::on()&&diskRoute&&!result.from_storage)
        Mesh_Trace::event("org_disk_fallback_generated",result.position.x,result.position.y,result.position.z,
            m_surface_verified_columns.contains(result.position.x,0,result.position.z),arrived->is_modified());
    // A successful read of a committed pure cache does not replace a known
    // procedural picture with authored geometry. Recheck the whole current
    // column, including pending writes; a failed try-lock remains conservative.
    const auto p=result.position;
    const bool retain=loaded&&result.from_procedural_cache&&!arrived->is_modified()&&
        retain_procedural_arrival_enabled()&&m_surface_verified_columns.contains(p.x,0,p.z)&&
        m_chunk_io&&m_gpu_persistence_region&&m_chunk_io->try_confirm_visual_column(m_gpu_persistence_region,p.x,p.z,
            Config::world_min_chunk_y,Config::world_max_chunk_y);
    if(retain&&Mesh_Trace::on())Mesh_Trace::event("org_far_proof_cache_arrival",p.x,p.y,p.z);
    if(arrived->is_modified()||(loaded&&!retain)){
        if(Mesh_Trace::on()&&m_surface_verified_columns.contains(result.position.x,0,result.position.z))
            Mesh_Trace::event("org_far_proof_arrival_revoke",result.position.x,result.position.y,result.position.z,
                result.from_storage,arrived->is_modified(),diskRoute);
        if(Mesh_Trace::on())for(const auto& t:m_surface_preview_tiles)if(t.contains(result.position.x,result.position.z)){
            Mesh_Trace::event("org_proxy_drop_arrival",result.position.x,result.position.y,result.position.z,t.span,
                arrived->is_modified(),result.from_storage);break;
        }
        drop_surface_preview(result.position.x,result.position.z);
    }else if(!arrived->has_blocks())
        drop_empty_surface_preview(result.position.x,result.position.y,result.position.z);
    m_chunk_arrival.begin(result.position);
    m_arrival_timing=result.timing;
    m_arrival_liquid_masks=std::move(result.liquid_masks);
    m_arrival_source_masks=std::move(result.source_masks);
    m_arrival_lease=result.lease;
    // Once the CPU acquires the chunk, gameplay can change it. Do not reuse
    // the procedural-source proof even if a later CPU save is byte-identical.
    // Even an unedited CPU acquisition must persist revocation at the next
    // unload/checkpoint. The tick itself must never wait for fsync. A staged
    // marker or a failed read may already have revoked cached admission.
    if(m_gpu_persistence_region && m_gpu_persistence_region->invalidate_recovery_snapshot(
        {result.position.x,result.position.y,result.position.z}))
        arrived->mark_modified();
    if(arrived->needs_work_snapshot())note_work_snapshot_dirty(*arrived);
    resume_chunk_arrival();
    return true;
}

bool Chunk_Manager::resume_chunk_arrival() noexcept {
    if (!m_chunk_arrival.pending()) return true;
    const auto position = m_chunk_arrival.position();
    if (!m_chunk_arrival.resume([this](const auto& p,size_t stage){
        apply_chunk_arrival_stage(p,stage);
    })) {
        m_chunk_arrival_deferred = true;
        return false;
    }
    // Single owner, allocation-free visibility commit. The lookup and both
    // render caches advance together. A neighbour may have been meshed while
    // this arrival was hidden, so invalidate its border again after a retry.
    ++m_chunk_set_epoch;
    if(m_world_generator)m_exact_visual.erase({int32_t(m_world_generator->get_dimension_id()),position.x,position.y,position.z});
    // Observe acceptance -> authoritative visibility, after a deferred journal
    // has really completed. Unsampled GPU promotion/capture results have None.
    if(m_arrival_timing.path!=Chunk_Residency::Pipeline_Path::None)
        m_deadline_latency.complete(m_arrival_timing,std::chrono::steady_clock::now());
    m_arrival_timing={};
    m_arrival_liquid_masks.reset();
    m_arrival_source_masks.reset();
    m_arrival_lease={};
    if(Mesh_Trace::on())if(const auto* c=m_chunks.find(position.x,position.y,position.z)){
        Mesh_Trace::point("org_ready",position,c->has_blocks());
        if(c->has_blocks())Mesh_Trace::point("voxel_visible",position);
    }
    if (m_chunk_arrival_deferred && (!m_vulkan_primary || capture_active())) {
        for (int dz=-1;dz<=1;++dz) for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
            if ((dx|dy|dz)==0) continue;
            if (auto* neighbor=get_chunk(position.x+dx,position.y+dy,position.z+dz))
                neighbor->mark_mesh_dirty();
        }
    }
    m_chunk_arrival_deferred = false;
    if (m_gpu_arrival_ticket) {
        const bool published=m_gpu_promotion_commit_inbox.publish_accepted(m_gpu_arrival_ticket);
        assert(published);
        (void)published;
        m_gpu_arrival_ticket=0;
    }
    return true;
}

void Chunk_Manager::notify_attachment_arrival(const glm::ivec3& position,const Chunk& arriving) {
    if(!m_attachment_arrival_listener&&!m_copper_arrival_listener)return;
    const auto has_ladder=[](const Chunk& c){
        return c.get_blocks().any_used_block([](Block_ID id){return Ladder_Mount::ladder(static_cast<Block_Types>(id));});
    };
    const auto has_flower=[](const Chunk& c){
        return c.get_blocks().any_used_block([](Block_ID id){return Double_Flower::part(static_cast<Block_Types>(id));});
    };
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    const glm::ivec3 step(n,h,n),origin=position*step;
    std::vector<glm::ivec3> invalid,flowers;
    const auto read=[&](glm::ivec3 q)->std::optional<Block_Types>{
        const auto cq=get_chunk_coords_for_world(q.x,q.y,q.z);
        const Chunk* c=cq==position?&arriving:get_chunk(cq.x,cq.y,cq.z);
        if(!c)return {};
        const auto local=q-cq*step;
        return c->get_block(local.x,local.y,local.z);
    };
    const auto consider_flower=[&](glm::ivec3 base){
        const auto lo=read(base),hi=read(base+glm::ivec3(0,1,0));
        if(!lo||!hi)return;
        const bool lower=Double_Flower::lower(*lo),upper=Double_Flower::upper(*hi);
        if(!lower&&!upper)return;
        if(lower&&upper&&Double_Flower::other(*lo)==*hi){
            const auto soil=read(base-glm::ivec3(0,1,0));
            if(!soil||Double_Flower::soil_for(*lo,*soil))return;
        }
        flowers.push_back(base);
    };
    const bool arriving_ladder=m_attachment_arrival_listener&&has_ladder(arriving),
               arriving_flower=m_attachment_arrival_listener&&has_flower(arriving);
    const bool arriving_copper=m_copper_arrival_listener&&arriving.get_blocks().any_used_block(
        [](Block_ID id){return Logic_Manager::arrival_candidate(static_cast<Block_Types>(id));});
    if(arriving_ladder||arriving_flower||arriving_copper){
        // No voxel scan without a live attachment in the palette.
        static thread_local std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
        static thread_local std::bitset<k_max_block_types> copper_ids;
        if(arriving_copper){
            copper_ids.reset();
            for(const auto id:arriving.get_blocks().palette())
                if(Logic_Manager::arrival_candidate(static_cast<Block_Types>(id)))copper_ids.set(id);
        }
        arriving.get_blocks().unpack(flat.data());
        for(size_t i=0;i<flat.size();++i){
            const auto type=static_cast<Block_Types>(flat[i]);
            const bool flower=arriving_flower&&Double_Flower::part(type);
            const bool ladder=arriving_ladder&&Ladder_Mount::ladder(type);
            const bool copper=arriving_copper&&copper_ids.test(flat[i]);
            if(!flower&&!ladder&&!copper)continue;
            const glm::ivec3 local(i%n,i/(n*n),(i/n)%n),cell=origin+local;
            if(copper)m_copper_arrival_listener(cell,type,arriving.get_meta(local.x,local.y,local.z));
            if(flower)consider_flower(Double_Flower::base(cell,type));
            else if(ladder&&Ladder_Mount::state(cell,arriving.get_meta(local.x,local.y,local.z),read,type)==Ladder_Mount::State::Missing)
                invalid.push_back(cell);
        }
    }
    if(!m_attachment_arrival_listener)return;
    // A wall may have been absent when the neighboring ladder was admitted.
    // Check only the touching plane of a neighbor with a used ladder entry.
    for(const auto delta:Ladder_Mount::directions){
        const auto q=position+delta;
        const auto* neighbor=get_chunk(q.x,q.y,q.z);
        if(!neighbor||!has_ladder(*neighbor))continue;
        const int axis=delta.x?0:2,along=axis==0?2:0;
        glm::ivec3 local{};local[axis]=delta[axis]>0?0:n-1;
        for(local.y=0;local.y<h;++local.y)for(local[along]=0;local[along]<n;++local[along]){
            if(!Ladder_Mount::ladder(neighbor->get_block(local.x,local.y,local.z)))continue;
            const auto facing=neighbor->get_meta(local.x,local.y,local.z);
            if(Ladder_Mount::offset(facing)!=-delta)continue;
            const auto cell=q*step+local;
            if(Ladder_Mount::state(cell,facing,read,neighbor->get_block(local.x,local.y,local.z))==Ladder_Mount::State::Missing)invalid.push_back(cell);
        }
    }
    // A hanging vine in the section below may have awaited its upper support.
    const auto below=position-glm::ivec3(0,1,0);
    if(const auto* neighbor=get_chunk(below.x,below.y,below.z);
       neighbor&&neighbor->get_blocks().any_used_block([](Block_ID id){return id==Block_ID(Wall_Vine::block);})){
        for(int z=0;z<n;++z)for(int x=0;x<n;++x){
            if(neighbor->get_block(x,h-1,z)!=Wall_Vine::block)continue;
            const auto cell=below*step+glm::ivec3(x,h-1,z);
            if(Ladder_Mount::state(cell,neighbor->get_meta(x,h-1,z),read,Wall_Vine::block)==Ladder_Mount::State::Missing)
                invalid.push_back(cell);
        }
    }
    // Vertical counterpart/soil may have been unknown on the earlier arrival.
    for(int dy:{-1,1}){
        const auto q=position+glm::ivec3(0,dy,0);
        const auto* neighbor=get_chunk(q.x,q.y,q.z);
        if(!neighbor||!has_flower(*neighbor))continue;
        const int y=dy>0?0:h-1;
        for(int z=0;z<n;++z)for(int x=0;x<n;++x){
            const auto type=neighbor->get_block(x,y,z);
            if(Double_Flower::part(type))consider_flower(Double_Flower::base(q*step+glm::ivec3(x,y,z),type));
        }
    }
    std::sort(flowers.begin(),flowers.end(),[](const auto& a,const auto& b){
        if(a.x!=b.x)return a.x<b.x;if(a.y!=b.y)return a.y<b.y;return a.z<b.z;
    });
    flowers.erase(std::unique(flowers.begin(),flowers.end()),flowers.end());
    if(!invalid.empty()||!flowers.empty())m_attachment_arrival_listener(std::move(invalid),std::move(flowers));
}

void Chunk_Manager::apply_chunk_arrival_stage(const glm::ivec3& position,size_t stage) {
    Chunk* new_chunk = m_chunks.find(position.x,position.y,position.z);
    assert(new_chunk); // unloading the journal position is forbidden
    switch(stage) {
    case 0:
        new_chunk->set_view_ring(view_ring_of(position),m_view_generation);
        set_hopper_chunk_active(position.x,position.y,position.z,true);
        {
            const auto contains=[&](const Chunk& chunk,Block_Types block){
                const auto& palette=chunk.get_blocks().palette();
                return std::find(palette.begin(),palette.end(),static_cast<Block_ID>(block))!=palette.end();
            };
            bool chest=false,sponge=false,water=false;
            for(const auto id:new_chunk->get_blocks().palette()){
                chest|=shared_chest_block(static_cast<Block_Types>(id));
                sponge|=id==static_cast<Block_ID>(Block_Types::Sponge);
                water|=Waterlogged::medium(static_cast<Block_Types>(id))==Block_Types::Water;
            }
            constexpr int n=Config::chunk_size,h=Config::chunk_height;
            const glm::ivec3 step(n,h,n),origin=position*step;
            if(chest || sponge){
                static thread_local std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
                new_chunk->get_blocks().unpack(flat.data());
                for(std::size_t i=0;i<flat.size();++i){
                    const auto id=flat[i];
                    if(!shared_chest_block(static_cast<Block_Types>(id)) && id!=static_cast<Block_ID>(Block_Types::Sponge))continue;
                    const auto p=origin+glm::ivec3(i%n,i/(n*n),(i/n)%n);
                    if(shared_chest_block(static_cast<Block_Types>(id)))refresh_chest_visual_neighbors(p);
                    else m_fluids.schedule(p,1);
                }
            }
            // A dry sponge on an already loaded boundary may have missed
            // water on the absent side. Inspect neighbour planes only if
            // this arrival contains water and that neighbour has a sponge.
            if(water){
                for(const auto& d:Sponge::neighbors){
                    const auto q=position+d;
                    const auto* near=m_chunks.find(q.x,q.y,q.z);
                    if(!near || !contains(*near,Block_Types::Sponge))continue;
                    const int axis=d.x?0:(d.y?1:2),u=(axis+1)%3,v=(axis+2)%3;
                    glm::ivec3 p{};
                    p[axis]=d[axis]>0?0:step[axis]-1;
                    for(p[u]=0;p[u]<step[u];++p[u])for(p[v]=0;p[v]<step[v];++p[v])
                        if(near->get_block(p.x,p.y,p.z)==Block_Types::Sponge)m_fluids.schedule(q*step+p,1);
                }
            }
        }
        break;
    case 1:
        m_processing_entities.set_resident({position.x,position.y,position.z},true);
        break;
    case 2:
        m_light_system.arrival_invalidate(position,false);
        break;
    case 3:
        m_light_system.arrival_invalidate(position,true);
        break;
    case 4:
        m_light_system.arrival_column(position);
        break;
    case 5: {
    // Discover active liquid boundaries. Light_System owns emitter discovery;
    // share the already unpacked block snapshot when liquids need it.
    {
{ OC_ZONE("apply: liquid scan and light arrival");
        const Block_Registry& registry = Block_Registry::get_instance();
        const uint8_t* liquid = registry.liquid_table();
        const uint8_t* fluid_passable = registry.fluid_passable_table();
        const uint16_t* fluid_delay = registry.fluid_tick_delay_table();
        const size_t id_capacity = registry.id_capacity();

        bool has_liquids = false;
        for (const Block_ID id : new_chunk->get_blocks().palette()) {
            if (static_cast<size_t>(id) < id_capacity && liquid[id] != 0u) {
                has_liquids = true;
                break;
            }
        }

        if(has_liquids){
            static_assert(Config::chunk_size==Arrival_Liquid_Masks::side&&Config::chunk_height==Arrival_Liquid_Masks::height);
            const auto receive=[&](Block_ID id){return id==static_cast<Block_ID>(Block_Types::Air)||size_t(id)>=id_capacity||fluid_passable[id]!=0;};
            const auto isLiquid=[&](Block_ID id){return size_t(id)<id_capacity&&liquid[id]!=0;};
            // Resolve external faces against current *visible* neighbors,
            // not against a stale worker snapshot or the procedural generator.
            const auto external=[&](int x,int y,int z){
                const int ox=x<0?-1:x>=Config::chunk_size?1:0;
                const int oy=y<0?-1:y>=Config::chunk_height?1:0;
                const int oz=z<0?-1:z>=Config::chunk_size?1:0;
                const Chunk* neighbor=get_chunk(position.x+ox,position.y+oy,position.z+oz);
                if(!neighbor)return true;
                return receive(static_cast<Block_ID>(neighbor->get_block(x-ox*Config::chunk_size,
                    y-oy*Config::chunk_height,z-oz*Config::chunk_size)));
            };
            const auto base=position*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            size_t scheduled=0;
            const auto emit=[&](int x,int y,int z){
                const auto id=static_cast<Block_ID>(new_chunk->get_block(x,y,z));
                m_fluids.schedule(base+glm::ivec3(x,y,z),std::max<uint16_t>(fluid_delay[id],uint16_t{1}));
                ++scheduled;
            };
            const auto start=std::chrono::steady_clock::now();
            if(m_arrival_liquid_masks)Arrival_Liquid_Masks::visit_prepared(*m_arrival_liquid_masks,external,emit);
            else{
                static thread_local std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
                new_chunk->get_blocks().unpack(flat.data());
                const auto masks=Arrival_Liquid_Masks::prepare(std::span<const Block_ID>(flat),isLiquid,receive);
                Arrival_Liquid_Masks::visit_prepared(masks,external,emit);
            }
            if(Mesh_Trace::on())Mesh_Trace::point("org_arrival_liquid",position,scheduled,bool(m_arrival_liquid_masks),
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
        }
        m_light_system.arrival_sources(position,new_chunk->get_blocks(),{},m_arrival_source_masks.get());
    }
}

        break;
    }
    case 6: {
    // Чанк с текущей водой (метаданные жидкости хранятся только у течений): тики
    // не сохраняются, поэтому назначаем их заново — иначе течение, оставшееся без источника
    // до выгрузки, так и висело бы в воздухе.
    if (new_chunk->get_blocks().has_meta()) {
        const int base_x = position.x * Config::chunk_size;
        const int base_y = position.y * Config::chunk_height;
        const int base_z = position.z * Config::chunk_size;
        const auto& entries=new_chunk->get_blocks().packed_meta_entries();
        for(const auto word:entries){
            const int index=static_cast<int>(Chunk_MetaWord::index(word));
            const int x = index % Config::chunk_size;
            const int z = (index / Config::chunk_size) % Config::chunk_size;
            const int y = index / (Config::chunk_size * Config::chunk_size);
            const Block_Types block = new_chunk->get_block(x, y, z);
            if(block==Block_Types::Frost_Sheet)
                m_fluids.schedule_frost({base_x+x,base_y+y,base_z+z},Frost_Step::load_ticks);
            if(Waterlogged::wet(get_block_props(block).shape,Chunk_MetaWord::value(word)))
                m_fluids.schedule({base_x+x,base_y+y,base_z+z},get_block_props(Block_Types::Water).fluid_tick_delay);
            if (get_block_props(Waterlogged::medium(block)).state == Block_State::Liquid) {
                m_fluids.schedule({base_x + x, base_y + y, base_z + z},
                                  get_block_props(Waterlogged::medium(block)).fluid_tick_delay);
            }
        }
    }

        break;
    }
    case 7: {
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
                Chunk* neighbor = get_chunk(position.x + dx, position.y + dy,
                                            position.z + dz);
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


}
        break;
    }
    case 8:
        new_chunk->set_view_ring(view_ring_of(position),m_view_generation);
        // Last journal stage only: an earlier failure can leave this chunk
        // private across ticks. Validate current optics immediately before
        // publication, and defer mesh submission (which may allocate/fail).
        if(m_light_system.finish_arrival(*new_chunk,position)){
            new_chunk->mark_mesh_dirty();
            m_dirty_scan_clean=false;
        }else if (new_chunk->get_mesh_version()==0) {
            new_chunk->mark_mesh_dirty();
            enqueue_mesh_rebuild(position.x,position.y,position.z,false,0,new_chunk);
        }
        // Last operation before visibility. If event allocation fails the
        // journal retries this stage, so no invalid support proof is lost.
        notify_attachment_arrival(position,*new_chunk);
        break;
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

bool Chunk_Manager::promotion_eligible(const glm::ivec3& p, uint64_t bound_claim, bool restore) {
    // The normal loader and view-ring arithmetic require a known player origin.
    if (!m_promotion_tracking_safe || !m_promotion_storage_bound ||
        !m_vulkan_primary || m_stop_workers || !m_world_generator || capture_active() ||
        m_player_chunk.x==std::numeric_limits<int>::min() ||
        p.y<Config::world_min_chunk_y || p.y>Config::world_max_chunk_y) return false;
    const auto safe=[](int v){const int64_t base=int64_t(v)*Config::chunk_size;
        return base>std::numeric_limits<int>::min() &&
            base+Config::chunk_size<=std::numeric_limits<int>::max();};
    if (!safe(p.x)||!safe(p.z)||m_chunks.contains(p.x,p.y,p.z)||
        m_requested_chunks.contains(p.x,p.y,p.z)||!is_chunk_wanted(p)) return false;
    // A procedural GPU source must never overwrite a previously saved chunk.
    // has_saved includes the pending writer queue. Legacy saves are also protected.
    // Retry a failed initial region binding before admitting new GPU authority.
    if(!m_gpu_persistence_region) m_gpu_persistence_region=m_world_file.open_region(m_generation_folder);
    const auto& region=m_gpu_persistence_region;
    if (!region) return false;
    // Bound claims may own their recovery copy. New procedural claims require
    // absence; restore claims require an explicit recovery disk proof.
    if (bound_claim) {
        const auto it=m_gpu_chunk_claims.find(p);
        if(it==m_gpu_chunk_claims.end() || it->second.serial!=bound_claim || !it->second.bound)return false;
    } else if(restore) {
        if(!m_chunk_io->try_confirm_recovery_snapshot(region,{p.x,p.y,p.z})) return false;
    } else if(!m_chunk_io->try_confirm_unsaved(region,{p.x,p.y,p.z})) return false;
    return m_legacy_index.presence({p.x,p.y,p.z})==Chunk_Residency::Legacy_Index::Presence::Absent;
}

void Chunk_Manager::drain_gpu_generation_stop(bool closing) {
    const auto update=m_gpu_producer_inbox.poll(closing);
    if(update.stopped) m_gpu_disabled.store(true); // also stop legacy material dispatches
    if(update.session==m_gpu_generation_producer) return;
    // Both installation and removal execute on the world owner. Bound claims
    // survive policy changes until their normal acknowledged retirement.
    prune_gpu_generation_claims(true);
    m_gpu_generation_producer=update.session;
    m_column_backlog_generation=0;
    m_load_backlog=true;
    if(m_gpu_generation_producer){
        m_gpu_visual_generation=0;
        m_unload_backlog=true;
    }
    m_next_gpu_visual_retry={};
}

size_t Chunk_Manager::recover_detached_gpu_claims() {
    // No GPU commands, writers or producer callbacks may survive this barrier.
    // Accepted CPU arrivals remain in the table/journal. The ordinary loader
    // checks the region (including successful GPU writes) before worldgen.
    drain_gpu_generation_stop(true);
    cancel_all_gpu_promotions();
    const auto count=m_gpu_chunk_claims.size();
    // Clear the foreign authority mirror BEFORE opening CPU admission. The
    // world epoch stays unchanged: CPU jobs already in flight remain valid.
    m_gpu_claim_read_view->begin_generation(m_generation_id);
    m_gpu_chunk_claims.clear();
    drain_gpu_claim_publications(true);
    drain_deferred_gpu_claim_cancels(true);
    m_column_backlog_generation=0;
    m_load_backlog=true;
    return count;
}

bool Chunk_Manager::gpu_generation_candidate(const glm::ivec3& position) const {
    if (!m_gpu_generation_producer || m_gpu_generation_producer->stopped() || !m_world_generator || !m_vulkan_primary ||
        !m_promotion_tracking_safe || !m_promotion_storage_bound || m_stop_workers || capture_active() ||
        m_player_chunk.x==std::numeric_limits<int>::min() ||
        m_player_chunk.y==std::numeric_limits<int>::min()) return false;
    const Gpu_World_Streaming::Window window{m_player_chunk.x,m_player_chunk_y,m_player_chunk.y,
        m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};
    return m_world_generator->hybrid_gpu_level_supported(position.y) &&
        Gpu_World_Streaming::candidate(window,position.x,position.y,position.z);
}

void Chunk_Manager::prune_gpu_generation_claims(bool all_pending) {
    bool changed=false;
    for (auto it=m_gpu_chunk_claims.begin();it!=m_gpu_chunk_claims.end();) {
        if (it->second.policy && !it->second.bound && (all_pending || !gpu_generation_candidate(it->first))) {
            m_gpu_claim_read_view->revoke(it->first.x,it->first.y,it->first.z,it->second.serial);
            it=m_gpu_chunk_claims.erase(it);changed=true;
        } else ++it;
    }
    if (changed) {m_column_backlog_generation=0;m_load_backlog=true;}
}

bool Chunk_Manager::prepare_surface_hints(bool cpu){
    if(capture_active()||!m_world_generator||!m_mesh_work_budget.generation_capacity(1))return false;
    // The V9 generator uses CPU block generation and Vulkan GPU meshing.
    // Use the GPU worldgen lane only when an actual certified producer exists.
    bool gpuOwned=false;
    if(m_vulkan_primary && m_gpu_generation_producer){
        for(auto bits=m_gpu_visual_backlog.height_mask();bits;bits&=bits-1)
            if(m_world_generator->hybrid_gpu_level_supported(Chunk_Residency::first(bits))){gpuOwned=true;break;}
    }
    if(cpu==gpuOwned)return false;
    // The surface lane affects only selection inside the existing GPU budget.
    // Use physical skylight, not time of day, to disable the heuristic in caves.
    const auto terrain=m_world_generator->get_dimension().terrain;
    bool surface=(terrain==Terrain_Mode::Noise||terrain==Terrain_Mode::Flat) && m_mesh_work_budget.pressure()<2;
    bool residentSky=false;
    if(surface && m_stream_forecast.exact){
        if(const auto* at=get_chunk(m_player_chunk.x,m_player_chunk_y,m_player_chunk.y)){
            const auto& q=m_stream_forecast.origin;
            const int x=std::clamp(int(q[0]),0,Config::chunk_size-1);
            const int y=std::clamp(int(q[1])+1,0,Config::chunk_height-1);
            const int z=std::clamp(int(q[2]),0,Config::chunk_size-1);
            surface=at->get_sky_light(x,y,z)>=12;residentSky=surface;
        }else if(terrain==Terrain_Mode::Noise){
            surface=m_player_chunk_y>=Chunk_Residency::section_y(World_Generator::sea_level());
        }
    }
    if(surface && !m_surface_lane){
        try {
            auto gen=world_generator_snapshot();
            m_surface_lane=std::make_unique<Chunk_Residency::Surface_Lane>(
                [gen=std::move(gen),terrain](int x,int z,Chunk_Residency::Surface_Lane::WorkKind kind){
                    const auto height=[&](int wx,int wz){return gen->get_height(wx,wz);};
                    const int sea=terrain==Terrain_Mode::Noise?World_Generator::sea_level():Config::world_min_y;
                    using Kind=Chunk_Residency::Surface_Lane::WorkKind;
                    Chunk_Residency::SurfaceHint hint{};
                    if(kind!=Kind::PreviewOnly)hint.priority=Chunk_Residency::surface_mask(x,z,height,sea);
                    if(kind!=Kind::Priority&&terrain==Terrain_Mode::Noise&&gen->get_dimension_id()==Dimension_Id::Overworld&&gen->get_dimension().ground)try{
                        hint.preview=Chunk_Residency::sample_surface_tile(x,z,height,[&](int wx,int wz,int){
                            const auto biome=gen->surface_biome_id(wx,wz);
                            switch(biome){
                                case Biome_Id::Desert:case Biome_Id::Cold_Desert:return uint16_t(Block_Types::Sand);
                                case Biome_Id::Badlands:return uint16_t(Block_Types::Red_Sand);
                                case Biome_Id::Ice_Fields:case Biome_Id::Tundra:case Biome_Id::Snowy_Taiga:return uint16_t(Block_Types::Snow_Block);
                                case Biome_Id::Stone_Desert:return uint16_t(Block_Types::Stone);
                                default:return uint16_t(Block_Types::Grass);
                            }
                        },sea,uint16_t(Block_Types::Water));
                        if(hint.preview&&Chunk_Residency::structure_proxy_enabled())try{
                            Chunk_Residency::attach_structure_column(*hint.preview,gen->structure_silhouette(x,z));
                        }catch(...){/* keep terrain preview even if an optional building fails */}
                    }catch(...){/* optional visual sample cannot disable the normal priority hint */}
                    if(Mesh_Trace::on())Mesh_Trace::event("org_surface_hint_work",x,z,int(kind),hint.preview.has_value());
                    return hint;
                });
        }catch(...){surface=false;} // ordinary traversal remains available
    }
    if(!surface&&m_mesh_work_budget.pressure()<2)clear_deferred_interior();
    if(m_surface_lane && (surface!=m_surface_lane_active||cpu!=m_surface_lane_cpu_mode))m_surface_lane->restart();
    m_surface_lane_cpu_mode=cpu;
    m_surface_lane_active=surface&&bool(m_surface_lane);
    if(m_surface_lane_active){
        using Key=Chunk_Residency::Surface_Lane::Key;
        const auto proxyMode=Chunk_Residency::surface_proxy_mode();
        const int baseFloor=proxyMode==Chunk_Residency::SurfaceProxyMode::Auto&&!m_surface_proxy_fade_allowed.load(std::memory_order_relaxed)
            ?std::numeric_limits<int>::max():Chunk_Residency::surface_proxy_min_distance(proxyMode,m_load_radius);
        const int proxyFloor=Chunk_Residency::visual_bridge_floor(baseFloor,m_load_radius,proxyMode,residentSky,
            Chunk_Residency::wide_horizon_enabled()&&Chunk_Residency::bridge_surface_enabled());
        static thread_local struct Preview_Floor {uint64_t owner=0,generation=0;int floor=-1;} lastPreviewFloor;
        if(lastPreviewFloor.owner!=m_chunk_lookup_identity||lastPreviewFloor.generation!=m_generation_id||lastPreviewFloor.floor!=proxyFloor){
            if(lastPreviewFloor.owner==m_chunk_lookup_identity&&lastPreviewFloor.generation==m_generation_id){
                m_surface_lane->restartPreview();m_surface_preview_cursor=0;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_bridge_floor",lastPreviewFloor.floor,proxyFloor,residentSky);
            }
            lastPreviewFloor={m_chunk_lookup_identity,m_generation_id,proxyFloor};
        }
        const bool previewEnabled=m_vulkan_primary&&proxyFloor<=m_load_radius&&
            terrain==Terrain_Mode::Noise&&m_world_generator->get_dimension_id()==Dimension_Id::Overworld&&m_world_generator->get_dimension().ground;
        const auto wantPreview=[&](Key k){
            const auto d=std::max(Gpu_World_Streaming::axisDistance(k.x,m_player_chunk.x),
                Gpu_World_Streaming::axisDistance(k.z,m_player_chunk.y));
            return d>=proxyFloor&&d<=m_load_radius && !m_surface_refined_columns.contains(k.x,0,k.z);
        };
        if(cpu){
            const Chunk_Residency::Surface_Columns columns{m_player_chunk.x,m_player_chunk.y,m_load_radius};
            // Storage proof has its own rotating cursor: transient Unknown
            // must be retried even after the height sampler has visited a
            // column. Never call storage from inside Surface_Lane's mutex.
            if(m_vulkan_primary&&(previewEnabled||
               (exact_visual_enabled()&&m_world_generator->get_generation_algorithm()==9&&
                m_world_generator->get_dimension_id()==Dimension_Id::Overworld))){
                static thread_local struct Proof_Cursor {
                    uint64_t owner=0,generation=0;size_t cursor=0;int x=0,z=0,radius=0;
                } proof;
                const auto jumped=std::max(Gpu_World_Streaming::axisDistance(proof.x,m_player_chunk.x),
                    Gpu_World_Streaming::axisDistance(proof.z,m_player_chunk.y));
                if(proof.owner!=m_chunk_lookup_identity||proof.generation!=m_generation_id||
                   proof.radius!=m_load_radius||jumped>std::max(2,m_load_radius/2))
                    proof={m_chunk_lookup_identity,m_generation_id,0,m_player_chunk.x,m_player_chunk.y,m_load_radius};
                proof.x=m_player_chunk.x;proof.z=m_player_chunk.y;
                const auto begin=std::chrono::steady_clock::now();
                size_t attempts=0,approved=0,probes=0;
                const bool bulkProof=previewEnabled&&m_load_radius>=32&&Chunk_Residency::bulk_macro_enabled();
                const size_t budget=bulkProof?(m_mesh_work_budget.pressure()?8:24):(m_mesh_work_budget.pressure()?4:8);
                const int nearProof=previewEnabled?std::min(proxyFloor,std::max(4,m_gpu_generation_cpu_radius+3)):std::max(4,m_gpu_generation_cpu_radius+3);
                for(;probes<std::min<size_t>(columns.size(),bulkProof?96:32)&&attempts<budget;){
                    ++probes;
                    if(proof.cursor>=columns.size())proof.cursor=0;
                    const auto [x,z]=bulkProof?columns.facing_at(proof.cursor++,m_surface_view_octant):columns.at(proof.cursor++);
                    const auto d=std::max(Gpu_World_Streaming::axisDistance(x,m_player_chunk.x),
                        Gpu_World_Streaming::axisDistance(z,m_player_chunk.y));
                    if(d>=nearProof&&!m_surface_verified_columns.contains(x,0,z)&&
                       !m_surface_refined_columns.contains(x,0,z)){
                        ++attempts;approved+=try_authorize_surface_column(x,z);
                    }
                    if(std::chrono::steady_clock::now()-begin>=std::chrono::microseconds(200))break;
                }
                if(attempts&&Mesh_Trace::on())Mesh_Trace::event("org_surface_proof",attempts,approved,probes,
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count());
            }
            // Build a small permutation for the independent preview lane.
            // Every fourth early request is swapped with one outer sample
            // of a wide candidate, leaving the other three for near detail.
            // The ordinary priority cursor and total work domain are unchanged.
            static thread_local struct Wide_Preview_Order {
                uint64_t owner=0,generation=0;
                int x=0,z=0,radius=0,octant=-1,floor=0;
                std::array<std::pair<size_t,size_t>,1536> swap{};
                size_t count=0;
            } wide;
            static const bool wideEnabled=[]{
                const char* flag=std::getenv("OPTICRAFT_ORGASM_SUPER_SURFACE");
                return !flag||flag[0]!='0';
            }();
            const bool broad=Chunk_Residency::wide_horizon_enabled();
            const bool prioritizeWide=wideEnabled&&previewEnabled&&m_load_radius>=Chunk_Residency::wide_min_radius(broad)&&m_surface_view_octant>=0;
            const size_t previewStart=previewEnabled?size_t(2*proxyFloor-1)*size_t(2*proxyFloor-1):columns.size();
            if(prioritizeWide&&(wide.owner!=m_chunk_lookup_identity||wide.generation!=m_generation_id||
                wide.x!=columns.x||wide.z!=columns.z||wide.radius!=columns.r||
                wide.octant!=m_surface_view_octant||wide.floor!=proxyFloor)){
                const bool cameraTurn=wide.owner==m_chunk_lookup_identity&&wide.generation==m_generation_id&&
                    wide.octant>=0&&wide.octant!=m_surface_view_octant;
                wide.owner=m_chunk_lookup_identity;wide.generation=m_generation_id;wide.x=columns.x;wide.z=columns.z;
                wide.radius=columns.r;wide.octant=m_surface_view_octant;wide.floor=proxyFloor;wide.count=0;
                const bool middle=Chunk_Residency::middle_horizon_enabled()&&broad&&Chunk_Residency::extended_horizon_enabled()&&columns.r>=24;
                const bool bulk=columns.r>=32&&Chunk_Residency::bulk_macro_enabled()&&Chunk_Residency::extended_horizon_enabled()&&broad;
                const auto order=Chunk_Residency::wide_region_order(columns,wide.octant,proxyFloor,broad,4,middle);
                const auto facingIndex=[&](int x,int z){
                    const int dx=x-columns.x,dz=z-columns.z,ring=std::max(std::abs(dx),std::abs(dz));
                    if(!ring)return size_t(0);
                    int at;
                    if(dz==-ring&&dx<ring)at=dx+ring;
                    else if(dx==ring&&dz<ring)at=2*ring+dz+ring;
                    else if(dz==ring&&dx>-ring)at=4*ring+ring-dx;
                    else at=6*ring+ring-dz;
                    const int offset=(at-wide.octant*ring+8*ring)%(8*ring);
                    const int i=offset==0?0:offset<=4*ring?2*offset-1:2*(8*ring-offset);
                    return size_t(2*ring-1)*size_t(2*ring-1)+size_t(i);
                };
                // Dense membership bitset avoids quadratic search while
                // re-prioritizing a large view. Rebuilt only on view changes.
                constexpr size_t maxColumns=size_t(2*Config::render_distance_max+1)*size_t(2*Config::render_distance_max+1);
                std::array<uint64_t,(maxColumns+63)/64> usedWords{};
                std::array<uint64_t,(maxColumns+63)/64> protectedWords{};
                // Bulk macros may take distant work ahead of the normal
                // ring, but must never steal the close visible bridge.
                // Protect the whole ring below 8 and the forward arc below
                // 12 before making any disjoint swaps.
                if(bulk)for(size_t i=previewStart;i<std::min<size_t>(columns.size(),23u*23u);++i){
                    const auto [x,z]=columns.facing_at(i,wide.octant);
                    const int d=std::max(std::abs(x-columns.x),std::abs(z-columns.z));
                    if(d<8||Chunk_Residency::surface_facing_rank(x,z,1,columns.x,columns.z,wide.octant)==2)
                        protectedWords[i/64]|=uint64_t{1}<<(i%64);
                }
                const auto used=[&](size_t i){return ((usedWords[i/64]|protectedWords[i/64])&(uint64_t{1}<<(i%64)))!=0;};
                const auto mark=[&](size_t i){usedWords[i/64]|=uint64_t{1}<<(i%64);};
                const bool extended=Chunk_Residency::extended_horizon_enabled()&&broad;
                const size_t swapLimit=extended&&columns.r>=24?wide.swap.size():broad?768u:256u;
                size_t nextEarly=previewStart;
                const auto offerRegion=[&](const auto& region,int span){
                    const int x=region.x,z=region.z;
                    const int minimum=span==8?Chunk_Residency::macro_near(columns.r,proxyFloor,bulk):Chunk_Residency::wide_near(columns.r,proxyFloor,broad,middle);
                    bool eligible=true;
                    for(int dz=0;dz<span&&eligible;++dz)for(int dx=0;dx<span;++dx){
                        const int d=std::max(std::abs(x+dx-columns.x),std::abs(z+dz-columns.z));
                        if(d<minimum||d>=columns.r){eligible=false;break;}
                    }
                    if(!eligible)return;
                    for(int dz=-1;dz<=span;++dz)for(int dx=-1;dx<=span;++dx){
                        if((dx==-1||dx==span)&&(dz==-1||dz==span))continue;
                        if(wide.count+2>swapLimit)return;
                        const size_t target=facingIndex(x+dx,z+dz);
                        if(target>=columns.size()||target<previewStart||used(target))continue;
                        const size_t stride=bulk&&span==8?1:broad?2:4;
                        while(nextEarly<columns.size()&&used(nextEarly))nextEarly+=stride;
                        const size_t early=nextEarly;nextEarly+=stride;
                        if(early>=columns.size()||target==early)continue;
                        wide.swap[wide.count++]={early,target};wide.swap[wide.count++]={target,early};
                        mark(early);mark(target);
                    }
                };
                // First preserve the closest four wide samples. Then
                // concentrate two macro footprints instead of scattering
                // distant requests that cannot yet form a complete tile.
                size_t ri=0;
                if(extended&&Chunk_Residency::macro_surface_enabled()&&columns.r>=32&&(!cameraTurn||bulk)){
                    for(;ri<std::min<size_t>(bulk?2:4,order.count);++ri)offerRegion(order.region[ri],4);
                    const auto macro=Chunk_Residency::wide_region_order(columns,wide.octant,proxyFloor,true,8,false,bulk);
                    for(size_t i=0;i<std::min<size_t>(bulk?6:2,macro.count);++i)offerRegion(macro.region[i],8);
                }
                for(;ri<order.count;++ri)offerRegion(order.region[ri],4);
                std::sort(wide.swap.begin(),wide.swap.begin()+wide.count,[](auto a,auto b){return a.first<b.first;});
            }
            m_surface_lane->pump(columns.size(),[&](size_t i){
                const auto [x,z]=columns.at(i);return Key{x,z};
            },
                [&](Key k){const int64_t d=std::max(Gpu_World_Streaming::axisDistance(k.x,m_player_chunk.x),
                    Gpu_World_Streaming::axisDistance(k.z,m_player_chunk.y));return d<=m_load_radius;},wantPreview,previewEnabled,
                previewStart,
                [&](size_t i){
                    if(prioritizeWide){const auto end=wide.swap.begin()+wide.count;
                        const auto it=std::lower_bound(wide.swap.begin(),end,i,[](auto e,size_t n){return e.first<n;});
                        if(it!=end&&it->first==i)i=it->second;
                    }
                    const auto [x,z]=columns.facing_at(i,m_surface_view_octant);return Key{x,z};
                });
        }else m_surface_lane->pump(m_gpu_visual_backlog.column_count(),[&](size_t i){
            const auto p=m_gpu_visual_backlog.column_at(i);return Key{p.x,p.z};
        },[&](Key k){return Gpu_World_Streaming::candidate(gpu_world_window_owner(),k.x,m_player_chunk_y,k.z);},wantPreview,previewEnabled);
    }
    return m_surface_lane_active;
}

void Chunk_Manager::set_surface_view_direction(float x,float z)noexcept{
    const int next=Chunk_Residency::surface_view_octant(x,z,m_surface_view_octant);
    if(next==m_surface_view_octant)return;
    m_surface_view_octant=next;
    m_surface_preview_cursor=0;
    if(m_surface_lane)m_surface_lane->restartPreview();
}
void Chunk_Manager::clear_surface_previews()noexcept{
    if(!m_surface_preview_tiles.empty()&&Mesh_Trace::on())Mesh_Trace::event("org_proxy_clear",m_surface_preview_tiles.size(),m_player_chunk.x,m_player_chunk.y,m_player_chunk_y);
    m_surface_preview_tiles.clear();m_surface_parent_refused.clear();m_surface_preview_frame.reset();m_surface_preview_dirty=false;m_surface_preview_cursor=0;
    if(m_surface_lane)m_surface_lane->restartPreview();
}
bool Chunk_Manager::exact_visual_background(int x,int y,int z)const noexcept{
    return m_world_generator&&m_exact_visual.size()&&m_exact_visual.suppress_background({int32_t(m_world_generator->get_dimension_id()),x,y,z});
}
std::shared_ptr<const OptiCraft::Vulkan::PreparedChunk> Chunk_Manager::exact_visual_snapshot(int x,int y,int z)const noexcept{
    if(!m_world_generator||!m_exact_visual.size())return {};
    const auto* p=m_exact_visual.image({int32_t(m_world_generator->get_dimension_id()),x,y,z});
    return p?*p:std::shared_ptr<const OptiCraft::Vulkan::PreparedChunk>{};
}
bool Chunk_Manager::exact_visual_far(const glm::ivec3& p)const{
    return m_vulkan_primary&&m_world_generator&&m_world_generator->get_generation_algorithm()==9&&
        m_world_generator->get_dimension_id()==Dimension_Id::Overworld&&!capture_active()&&
        std::max(Gpu_World_Streaming::axisDistance(p.x,m_player_chunk.x),Gpu_World_Streaming::axisDistance(p.z,m_player_chunk.y))>
            m_gpu_generation_cpu_radius+2&&
        chunk_job_priority(p.x,p.y,p.z)>=Chunk_Residency::Forecast::background;
}
void Chunk_Manager::clear_exact_visual(){
    if(!m_exact_visual.size())return;
    m_exact_visual.clear();++m_chunk_set_epoch;m_column_backlog_generation=0;m_load_backlog=true;
}
void Chunk_Manager::refresh_exact_visual(){
    if(!m_exact_visual.size())return;
    const auto r=m_exact_visual.refresh(
        [&](const auto& k){return is_chunk_wanted({k.x,k.y,k.z});},
        [&](const auto& k){return !exact_visual_far({k.x,k.y,k.z});},
        [&](const auto& k){reactivate_column(k.x,k.z,Chunk_Residency::layer(k.y));});
    if(r.retired)++m_chunk_set_epoch;
    if(Mesh_Trace::on()&&(r.retired||r.newAuthority))Mesh_Trace::event("org_exact_visual_refresh",r.retired,r.newAuthority,m_exact_visual.size(),m_exact_visual.bytes());
}
bool Chunk_Manager::try_defer_interior(const glm::ivec3& p){
    if(!exact_visual_enabled()||!m_surface_lane||!m_surface_lane_active||
       !exact_visual_far(p)||!m_surface_verified_columns.contains(p.x,0,p.z))return false;
    const auto mask=m_surface_lane->priority_mask({p.x,p.z});
    if(!mask||!*mask)return false;
    // A sampled surface is only a priority hint, never a proof of absence.
    // Keep a full vertical section on each side of the sampled visible band.
    const auto halo=*mask|(*mask<<1)|(*mask>>1);
    if(halo&Chunk_Residency::layer(p.y))return false;
    if(!m_deferred_interior.add(p.x,p.y,p.z))return false;
    if(Mesh_Trace::on())Mesh_Trace::point("org_defer_interior",p,m_deferred_interior.size(),m_deferred_interior.columns());
    return true;
}
void Chunk_Manager::clear_deferred_interior(){
    if(!m_deferred_interior.size())return;
    m_deferred_interior.clear();m_column_backlog_generation=0;m_load_backlog=true;
}
void Chunk_Manager::reactivate_column(int x,int z,Chunk_Residency::Mask mask)noexcept{
    if(!mask)return;
    m_load_backlog=true;
    // A valid plan already contains all other wanted coordinates. Append the
    // returned mask; normal duplicate checks prevent duplicate admission.
    // Invalid plans are rediscovered by the existing recovery path.
    if(m_column_backlog_generation!=m_generation_id)return;
    try{
        Chunk_Residency::append(m_column_load_backlog,x,z,mask,
            [&](int y){return chunk_job_priority(x,y,z);});
        if(Mesh_Trace::on())Mesh_Trace::point("org_reactivate_mask",glm::ivec3{x,0,z},std::popcount(mask));
    }catch(const std::bad_alloc&){m_column_backlog_generation=0;}
}
void Chunk_Manager::reprioritize_unsent_columns()noexcept{
    if(m_column_backlog_generation!=m_generation_id){m_load_backlog=true;return;}
    const size_t before=m_column_load_backlog.size()-std::min(m_column_load_backlog.size(),m_column_load_backlog_cursor);
    const auto start=std::chrono::steady_clock::now();
    try{
        Chunk_Residency::reprioritize_suffix(m_column_load_backlog,m_column_load_backlog_cursor,
            [&](int x,int y,int z){return chunk_job_priority(x,y,z);},&m_stream_forecast,
            m_player_chunk.x,m_player_chunk_y,m_player_chunk.y);
        m_column_load_backlog_cursor=0;m_load_backlog=!m_column_load_backlog.empty();
        if(Mesh_Trace::on())Mesh_Trace::event("org_reprioritize_suffix",before,m_column_load_backlog.size(),
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
    }catch(const std::bad_alloc&){m_column_backlog_generation=0;m_load_backlog=true;}
}
void Chunk_Manager::refresh_deferred_interior(){
    if(!m_deferred_interior.size())return;
    // The deferred store exists only in V9 Overworld. Apply one vertical
    // window mask per column; only predicted-contact columns inspect Y bits.
    const auto band=Chunk_Residency::levels(
        std::max(Config::world_min_chunk_y,m_player_chunk_y-m_vertical_half),
        std::min(Config::world_max_chunk_y,m_player_chunk_y+m_vertical_half));
    const auto outcome=m_deferred_interior.refresh_masks(
        [&](int x,int z)->Chunk_Residency::Mask{
            const auto dist=std::max(Gpu_World_Streaming::axisDistance(x,m_player_chunk.x),
                Gpu_World_Streaming::axisDistance(z,m_player_chunk.y));
            return dist<=m_load_radius?band:0;
        },[&](int x,int z,Chunk_Residency::Mask bits)->Chunk_Residency::Mask{
            const int dx=x-m_player_chunk.x,dz=z-m_player_chunk.y;
            if(std::max(std::abs(dx),std::abs(dz))<=m_gpu_generation_cpu_radius+2)return bits;
            if(m_stream_forecast.outside(dx,dz))return 0;
            Chunk_Residency::Mask urgent=0;
            for(;bits;bits&=bits-1){
                const int y=Chunk_Residency::first(bits);
                if(chunk_job_priority(x,y,z)<Chunk_Residency::Forecast::background)urgent|=Chunk_Residency::layer(y);
            }
            return urgent;
        },[&](int x,int z,Chunk_Residency::Mask mask){reactivate_column(x,z,mask);});
    if(Mesh_Trace::on()&&(outcome.urgent||outcome.canceled))
        Mesh_Trace::event("org_defer_refresh",outcome.canceled,outcome.urgent,m_deferred_interior.size());
}
void Chunk_Manager::advance_deferred_interior(){
    if(!m_deferred_interior.size()||m_load_backlog||m_mesh_work_budget.pressure()!=0||m_chunk_arrival.pending()||
       m_requested_chunks.size()>=std::max<size_t>(1,max_inflight_chunks()/4))return;
    // Only after the ordinary surface-prioritized plan has been issued.
    // Bound work to 4 independent background admissions per update.
    for(size_t n=0;n<4;++n){
        const auto next=m_deferred_interior.first_pending();if(!next)break;
        const glm::ivec3 p{next->x,next->y,next->z};
        if(!is_chunk_wanted(p)||m_chunks.contains(p.x,p.y,p.z)||m_requested_chunks.contains(p.x,p.y,p.z)){
            m_deferred_interior.erase(p.x,p.y,p.z);continue;
        }
        Chunk_Job job{p,m_generation_id,chunk_job_priority(p.x,p.y,p.z)};
        if(!enqueue_chunk_column_load(p.x,p.z,std::span<const Chunk_Job>(&job,1)))break;
        m_deferred_interior.erase(p.x,p.y,p.z);
        if(Mesh_Trace::on())Mesh_Trace::point("org_defer_release",p,m_deferred_interior.size());
    }
}
void Chunk_Manager::drop_surface_preview(int x,int z)noexcept{
    if(m_deferred_interior.size()&&m_deferred_interior.erase_column(x,z)){
        m_column_backlog_generation=0;m_load_backlog=true;
    }
    if(m_exact_visual.erase_column(x,z)){
        ++m_chunk_set_epoch;m_column_backlog_generation=0;m_load_backlog=true;
    }
    // A previously verified picture can stay behind the live natural
    // liquid transition until exact draw, but it is not unmodified proof.
    // A direct edit or storage arrival always removes this visual hold.
    if(!m_processing_fluid_ticks)m_far_fluid_visual_holds.erase(x,z);
    else if(arrival_provenance_enabled()&&m_surface_verified_columns.contains(x,0,z)){
        m_far_fluid_visual_holds.set(x,z);
        if(Mesh_Trace::on()&&m_far_fluid_visual_holds.contains(x,z))
            Mesh_Trace::event("org_far_fluid_hold",x,z);
    }
    if(m_surface_preview_tiles.empty()&&m_surface_verified_columns.empty()&&m_surface_refined_columns.empty())return;
    if(Mesh_Trace::on()&&m_surface_verified_columns.contains(x,0,z))
        Mesh_Trace::event("org_far_proof_drop",x,z,m_processing_fluid_ticks,
            m_surface_refined_columns.contains(x,0,z));
    m_surface_verified_columns.erase(x,0,z);m_surface_refined_columns.erase(x,0,z);
    if(m_surface_preview_tiles.empty())return;
    bool changed=false;
    if(Chunk_Residency::surface_column_retain_enabled()){
        for(auto& t:m_surface_preview_tiles)if(t.exclude_column(x,z)){
            changed=true;
            if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_mask_column",x,z,t.span,std::popcount(t.coverage_mask()),t.x,t.z);
        }
        if(changed)std::erase_if(m_surface_preview_tiles,[](const auto& t){return !t.coverage_mask();});
    }else changed=std::erase_if(m_surface_preview_tiles,[&](const auto& t){
        if(!t.contains(x,z))return false;
        if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_drop_column",x,z,t.span,t.x,t.z);
        return true;
    })!=0;
    if(changed){
        // Drop the immutable publication before any later view can capture a
        // known stale visual copy. Rebuild the remaining tiles on the owner.
        m_surface_preview_frame.reset();m_surface_preview_dirty=true;
    }
}
void Chunk_Manager::drop_empty_surface_preview(int x,int y,int z)noexcept{
    if(m_surface_preview_tiles.empty())return;
    // An empty authoritative section may be omitted from the Vulkan feed, so
    // no mesh publication will arrive to acknowledge the approximate surface.
    // Never leave a phantom mountain over proven empty data.
    for(const auto& t:m_surface_preview_tiles)if(t.contains(x,z)){
        if(t.span>=4&&t.superDetail){
            const auto k=Chunk_Residency::super_column(x-t.x,z-t.z,t.span);
            if(Chunk_Residency::section_y(int(t.superDetail->columnTop[k])-1)==y){
                if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_drop_empty",x,y,z,t.span);
                drop_surface_preview(x,z);return;
            }
            break;
        }
        for(size_t i=0;i<t.cells.size();++i)if(t.cellColumn(i)==std::pair{x,z}&&Chunk_Residency::section_y(int(t.cells[i].top)-1)==y){
            if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_drop_empty",x,y,z,t.span);
            drop_surface_preview(x,z);return;
        }
        break;
    }
}
bool Chunk_Manager::try_authorize_surface_column(int x,int z){
    if(m_surface_refined_columns.contains(x,0,z)||!m_gpu_persistence_region)return false;
    const bool verified=m_surface_verified_columns.contains(x,0,z);
    for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y){
        if(const auto* resident=m_chunks.find(x,y,z);resident&&resident->is_modified()){
            m_surface_verified_columns.erase(x,0,z);return false;
        }
        if(!verified&&(cpu_generation_excluded({x,y,z})||
           m_legacy_index.presence({x,y,z})!=Chunk_Residency::Legacy_Index::Presence::Absent))return false;
    }
    if(verified)return true;
    const bool proven=procedural_visual_proof_enabled()?
        m_chunk_io->try_confirm_visual_column(m_gpu_persistence_region,x,z,Config::world_min_chunk_y,Config::world_max_chunk_y):
        m_chunk_io->try_confirm_unsaved_column(m_gpu_persistence_region,x,z,Config::world_min_chunk_y,Config::world_max_chunk_y);
    if(!proven)return false;
    // Bounded session-only evidence. Authored changes and disk-selected
    // arrivals revoke it; generated procedural cache writes do not create
    // a new authority after a known-absent observation.
    try{
        // Proof is cache evidence, not authority. Retire one old entry on
        // sustained exploration rather than discarding every verified column.
        // Explicit edits/disk arrivals still revoke their own XZ proof.
        static thread_local struct Proof_FIFO {
            uint64_t owner=0,generation=0;
            size_t head=0,count=0;
            std::array<std::pair<int,int>,8192> entries{};
        } fifo;
        if(fifo.owner!=m_chunk_lookup_identity||fifo.generation!=m_generation_id||
           m_surface_verified_columns.empty()){
            fifo.owner=m_chunk_lookup_identity;fifo.generation=m_generation_id;fifo.head=0;fifo.count=0;
        }
        if(fifo.count==fifo.entries.size()){
            const auto [ox,oz]=fifo.entries[fifo.head];
            m_surface_verified_columns.erase(ox,0,oz);
            fifo.head=(fifo.head+1)%fifo.entries.size();--fifo.count;
        }
        // A manager handoff can lose the thread-local ordering. Fall back
        // conservatively rather than exceed the fixed proof budget.
        if(m_surface_verified_columns.size()>=fifo.entries.size())m_surface_verified_columns.clear();
        m_surface_verified_columns.insert(x,0,z);
        fifo.entries[(fifo.head+fifo.count)%fifo.entries.size()]={x,z};++fifo.count;
        return true;
    }catch(const std::bad_alloc&){return false;}
}
Chunk_Residency::Far_Horizon_Window Chunk_Manager::far_horizon_window()const{
    Chunk_Residency::Far_Horizon_Window result;
    if(!m_far_horizon||!m_far_horizon->snapshot()||m_player_chunk.x==std::numeric_limits<int>::min())return result;
    const int r=m_load_radius;
    result.x=m_player_chunk.x-r;result.z=m_player_chunk.y-r;result.side=2*r+1;
    result.bits.resize((size_t(result.side)*result.side+31)/32);
    result.belowExclusive=m_has_last_pos?
        Chunk_Residency::far_below_cutoff_at(m_player_chunk_y,r,m_last_player_pos.y,m_player_velocity.y,m_deadline_latency.horizon()):
        Chunk_Residency::far_below_cutoff(m_player_chunk_y,r);
    if(result.belowExclusive>Config::world_min_chunk_y)result.belowBits.resize(result.bits.size());
    const bool provenance=arrival_provenance_enabled();
    static const bool bulkMask=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_BULK_WINDOW");return !v||v[0]!='0';}();
    const bool bulk=provenance&&bulkMask;
    if(bulk)Chunk_Residency::fill_far_distant_columns(result,Chunk_Residency::far_horizon_protected_radius);
    const int scan=bulk?std::min(r,Chunk_Residency::far_horizon_protected_radius):r;
    for(int dz=-scan;dz<=scan;++dz)for(int dx=-scan;dx<=scan;++dx){
        const int x=m_player_chunk.x+dx,z=m_player_chunk.y+dz;
        // The user's large first view is approximate outside the immediate
        // interaction/physics zone, including pending distant disk data.
        // It never becomes block authority. Inside the protected ring only
        // previously verified evidence may supply a temporary picture.
        const bool distant=std::max(std::abs(dx),std::abs(dz))>Chunk_Residency::far_horizon_protected_radius;
        // Refined is a local tile receipt, not a promise that the exact GPU
        // image will remain resident. Outside the protected ring the render
        // owner compares live publications each frame instead of a sticky
        // receipt. Near the player only strict proof or a prior verified
        // liquid-only visual hold may supply a picture.
        if(provenance&&distant)result.set(x,z);
        else if(!m_surface_refined_columns.contains(x,0,z)&&(distant||m_surface_verified_columns.contains(x,0,z)||
                (provenance&&m_far_fluid_visual_holds.contains(x,z))))result.set(x,z);
        else if(!distant&&!result.belowBits.empty())result.mark_below(x,z);
    }
    return result;
}
void Chunk_Manager::update_surface_previews(){
    const auto proxyMode=Chunk_Residency::surface_proxy_mode();
    const int baseFloor=proxyMode==Chunk_Residency::SurfaceProxyMode::Auto&&!m_surface_proxy_fade_allowed.load(std::memory_order_relaxed)
        ?std::numeric_limits<int>::max():Chunk_Residency::surface_proxy_min_distance(proxyMode,m_load_radius);
    bool residentSky=false;
    if(m_stream_forecast.exact)if(const auto* at=get_chunk(m_player_chunk.x,m_player_chunk_y,m_player_chunk.y)){
        const auto& q=m_stream_forecast.origin;
        const int x=std::clamp(int(q[0]),0,Config::chunk_size-1);
        const int y=std::clamp(int(q[1])+1,0,Config::chunk_height-1);
        const int z=std::clamp(int(q[2]),0,Config::chunk_size-1);
        residentSky=at->get_sky_light(x,y,z)>=12;
    }
    const int proxyFloor=Chunk_Residency::visual_bridge_floor(baseFloor,m_load_radius,proxyMode,residentSky,
        Chunk_Residency::wide_horizon_enabled()&&Chunk_Residency::bridge_surface_enabled());
    if(proxyFloor>m_load_radius||!m_vulkan_primary||!m_surface_lane_active||!m_surface_lane||
       !m_gpu_persistence_region||capture_active()||
       (m_world_generator->get_dimension().terrain!=Terrain_Mode::Noise||m_world_generator->get_dimension_id()!=Dimension_Id::Overworld||!m_world_generator->get_dimension().ground)){
        if(!m_surface_preview_tiles.empty()||m_surface_preview_frame)clear_surface_previews();
        return;
    }
    // Do not retain a sky proxy after descending into a cave while the
    // authoritative CPU backlog is already drained.
    if(m_stream_forecast.exact)if(const auto* at=get_chunk(m_player_chunk.x,m_player_chunk_y,m_player_chunk.y)){
        const auto& q=m_stream_forecast.origin;
        const int x=std::clamp(int(q[0]),0,Config::chunk_size-1);
        const int y=std::clamp(int(q[1])+1,0,Config::chunk_height-1);
        const int z=std::clamp(int(q[2]),0,Config::chunk_size-1);
        if(at->get_sky_light(x,y,z)<12){clear_surface_previews();return;}
    }
    // The render owner confirms a completely refined tile in the exact
    // immutable frame. Retire its preview slot only then. The coordinates
    // are copied from that frame; a reused index in a newer frame is not
    // mistaken for the preceding tile.
    if(m_surface_preview_frame){
        const auto words=m_surface_preview_frame->acknowledgements();
        for(size_t page=0;page<words.size();++page){
          auto bits=words[page];
          while(bits){
            const size_t at=page*64+std::countr_zero(bits);bits&=bits-1;
            if(at>=m_surface_preview_frame->tiles.size())continue;
            const auto& finished=m_surface_preview_frame->tiles[at];
            if(std::erase_if(m_surface_preview_tiles,[&](const auto& t){return t.x==finished.x&&t.z==finished.z&&t.span==finished.span&&t.coverage_mask()==finished.coverage_mask();})){
                m_surface_preview_dirty=true;
                for(int dz=0;dz<finished.span;++dz)for(int dx=0;dx<finished.span;++dx){
                    if(!finished.contains(finished.x+dx,finished.z+dz))continue;
                    m_surface_verified_columns.erase(finished.x+dx,0,finished.z+dz);
                    try{
                        if(m_surface_refined_columns.size()>=8192)m_surface_refined_columns.clear();
                        m_surface_refined_columns.insert(finished.x+dx,0,finished.z+dz);
                    }catch(const std::bad_alloc&){}
                }
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_refined",finished.x,finished.z);
            }
          }
        }
    }
    const bool extended=Chunk_Residency::extended_horizon_enabled()&&Chunk_Residency::wide_horizon_enabled();
    const bool dense=Chunk_Residency::dense_horizon_enabled();
    const size_t limit=Chunk_Residency::surface_tile_budget(m_load_radius,extended,dense);
    using Key=Chunk_Residency::Surface_Lane::Key;
    const auto distance=[&](int x,int z){return std::max(Gpu_World_Streaming::axisDistance(x,m_player_chunk.x),
        Gpu_World_Streaming::axisDistance(z,m_player_chunk.y));};
    const auto eligible=[&](int x,int z){
        const auto d=distance(x,z);return d>=proxyFloor&&d<=m_load_radius;
    };
    const auto invalidColumn=[&](int x,int z,const Chunk_Residency::SurfaceTile& t){
        if(!eligible(x,z)){
            if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_drop_window",x,z,t.span,proxyFloor);
            return true;
        }
        for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y)
            if(const auto* c=m_chunks.find(x,y,z);c&&c->is_modified()){
                if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_drop_modified",x,y,z,t.span);
                return true;
            }
        return false;
    };
    if(Chunk_Residency::surface_column_retain_enabled()){
        for(auto& t:m_surface_preview_tiles)for(int dz=0;dz<t.span;++dz)for(int dx=0;dx<t.span;++dx){
            const int x=t.x+dx,z=t.z+dz;
            if(t.contains(x,z)&&invalidColumn(x,z,t)&&t.exclude_column(x,z)){
                m_surface_preview_dirty=true;
                m_surface_verified_columns.erase(x,0,z);m_surface_refined_columns.erase(x,0,z);
                if(Mesh_Trace::on())Mesh_Trace::event("org_proxy_mask_column",x,z,t.span,std::popcount(t.coverage_mask()),t.x,t.z);
            }
        }
        std::erase_if(m_surface_preview_tiles,[](const auto& t){return !t.coverage_mask();});
    }else{
        const auto validTile=[&](const Chunk_Residency::SurfaceTile& t){
            for(int dz=0;dz<t.span;++dz)for(int dx=0;dx<t.span;++dx)
                if(invalidColumn(t.x+dx,t.z+dz,t))return false;
            return true;
        };
        if(std::erase_if(m_surface_preview_tiles,[&](const auto& t){return !validTile(t);}))
            m_surface_preview_dirty=true;
    }
    if(m_surface_preview_tiles.size()>limit){
        // Settings decreased the visual budget. Preserve near and landmark
        // hints first; this does not alter any authoritative residency.
        std::sort(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),[&](const auto& a,const auto& b){
            if(bool(a.structures)!=bool(b.structures))return bool(a.structures);
            const auto da=distance(a.x+a.span/2,a.z+a.span/2),db=distance(b.x+b.span/2,b.z+b.span/2);
            if(da!=db)return da<db;
            if(a.z!=b.z)return a.z<b.z;
            return a.x<b.x;
        });
        m_surface_preview_tiles.resize(limit);m_surface_preview_dirty=true;
    }
    const auto child=[&](int x,int z){return m_surface_lane->preview(Key{x,z});};
    static const bool super_enabled=[]{
        const char* flag=std::getenv("OPTICRAFT_ORGASM_SUPER_SURFACE");
        return !flag||flag[0]!='0';
    }();
    const bool broad=Chunk_Residency::wide_horizon_enabled();
    const bool middle=Chunk_Residency::middle_horizon_enabled()&&broad&&extended&&m_load_radius>=24;
    const int wideNear=Chunk_Residency::wide_near(m_load_radius,proxyFloor,broad,middle);
    const int parentNear=Chunk_Residency::parent_near(m_load_radius,proxyFloor,broad,middle);
    const bool nearBridge=middle&&proxyFloor<=4&&Chunk_Residency::near_bridge_enabled()&&m_surface_view_octant>=0;
    // A third tier never crosses the exact/near boundary. Convert a parent
    // only with all four immutable child parents ready; no transient holes.
    bool superChanged=false;
    for(size_t i=0;i<m_surface_preview_tiles.size();++i){
        const auto parent=m_surface_preview_tiles[i];
        if(parent.span<4||m_surface_preview_tiles.size()+3>limit)continue;
        const int half=parent.span/2;
        auto near=std::numeric_limits<uint64_t>::max();
        for(int dz=0;dz<parent.span;++dz)for(int dx=0;dx<parent.span;++dx)
            if(parent.contains(parent.x+dx,parent.z+dz))near=std::min<uint64_t>(near,distance(parent.x+dx,parent.z+dz));
        const int splitNear=parent.span==8?(m_load_radius<32?m_load_radius+1:Chunk_Residency::macro_near(m_load_radius,proxyFloor,extended&&Chunk_Residency::bulk_macro_enabled())-1):(broad?wideNear-1:16);
        if(near>=uint64_t(splitNear))continue;
        std::array<Chunk_Residency::SurfaceTile,4> smaller;
        bool ready=true;size_t count=0;
        for(size_t k=0;k<4;++k){
            const int x=parent.x+int(k%2)*half,z=parent.z+int(k/2)*half;
            bool active=false;
            for(int dz=0;dz<half;++dz)for(int dx=0;dx<half;++dx)active|=parent.contains(x+dx,z+dz);
            if(!active)continue;
            auto t=half==4?Chunk_Residency::aggregate_super_surface_region(x,z,child):Chunk_Residency::aggregate_surface_region(x,z,child);
            if(!t){ready=false;break;}
            for(int dz=0;dz<half;++dz)for(int dx=0;dx<half;++dx)if(!parent.contains(x+dx,z+dz))t->exclude_column(x+dx,z+dz);
            if(t->coverage_mask())smaller[count++]=std::move(*t);
        }
        if(!ready||!count)continue;
        try{
            m_surface_preview_tiles.reserve(m_surface_preview_tiles.size()+count-1);
            m_surface_preview_tiles[i]=std::move(smaller[0]);
            for(size_t k=1;k<count;++k)m_surface_preview_tiles.push_back(std::move(smaller[k]));
            m_surface_preview_dirty=true;superChanged=true;
            if(Mesh_Trace::on())Mesh_Trace::event(parent.span==8?"org_surface_macro_split":"org_surface_super_split",parent.x,parent.z);
            break;
        }catch(const std::bad_alloc&){}
    }
    // Contract parent regions only when all four immutable child samples
    // exist and the new frame fits; never show both levels of the same region.
    for(size_t i=0;i<m_surface_preview_tiles.size();++i){
        const auto parent=m_surface_preview_tiles[i];
        if(parent.span!=2||m_surface_preview_tiles.size()+3>limit)continue;
        uint64_t near=std::numeric_limits<uint64_t>::max();
        for(size_t k=0;k<4;++k){const auto [x,z]=parent.cellColumn(k);if(parent.contains(x,z))near=std::min<uint64_t>(near,distance(x,z));}
        if(near>=uint64_t(nearBridge?proxyFloor:(broad?parentNear-1:12)))continue;
        std::array<Chunk_Residency::SurfaceTile,4> fine;bool ready=true;size_t count=0;
        for(size_t k=0;k<4;++k){
            auto [x,z]=parent.cellColumn(k);if(!parent.contains(x,z))continue;
            const auto* p=child(x,z);
            if(!p){ready=false;break;}fine[count++]=*p;
        }
        if(!ready||!count)continue;
        try{
            m_surface_preview_tiles.reserve(m_surface_preview_tiles.size()+count-1);
            m_surface_preview_tiles[i]=fine[0];
            for(size_t k=1;k<count;++k)m_surface_preview_tiles.push_back(fine[k]);
            m_surface_preview_dirty=true;
        }catch(const std::bad_alloc&){}
    }
    const auto untouched=[&](int x,int z){return try_authorize_surface_column(x,z);};
    const auto exactEmpty=[&](const Chunk_Residency::SurfaceTile& tile){
        if(tile.span>=4&&tile.superDetail){
            for(int dz=0;dz<tile.span;++dz)for(int dx=0;dx<tile.span;++dx){
                if(!tile.contains(tile.x+dx,tile.z+dz))continue;
                const auto k=Chunk_Residency::super_column(dx,dz,tile.span);
                const auto* c=get_chunk(tile.x+dx,Chunk_Residency::section_y(int(tile.superDetail->columnTop[k])-1),tile.z+dz);
                if(c&&!c->has_blocks())return true;
            }
            return false;
        }
        for(size_t i=0;i<tile.cells.size();++i){
            const auto [x,z]=tile.cellColumn(i);
            if(!tile.contains(x,z))continue;
            const auto* c=get_chunk(x,Chunk_Residency::section_y(int(tile.cells[i].top)-1),z);
            if(c&&!c->has_blocks())return true;
        }
        return false;
    };
    const auto coarseWanted=[&](int x,int z){
        for(int dz=0;dz<2;++dz)for(int dx=0;dx<2;++dx)
            if(distance(x+dx,z+dz)<uint64_t(parentNear)||!eligible(x+dx,z+dz))return false;
        return true;
    };
    const Chunk_Residency::Surface_Columns columns{m_player_chunk.x,m_player_chunk.y,m_load_radius};
    const auto rank=[&](int x,int z,int span){return Chunk_Residency::surface_facing_rank(
        x,z,span,m_player_chunk.x,m_player_chunk.y,m_surface_view_octant);};
    size_t replacements=0;
    const auto victim=[&](int x,int z,int span)->std::optional<size_t>{
        if(replacements>=2||m_surface_view_octant<0)return {};
        int best=rank(x,z,span);std::optional<size_t> result;
        for(size_t i=0;i<m_surface_preview_tiles.size();++i){
            const auto& t=m_surface_preview_tiles[i];if(t.span!=span)continue;
            const int r=rank(t.x,t.z,t.span);
            if(t.structures&&r>=1)continue; // keep visible landmarks
            if(r<best){best=r;result=i;}
        }
        return result;
    };
    // Independently offer aligned wide regions along the far view ray.
    // Waiting for four near-ring parents is insufficient: the normal parent
    // budget may fill before it ever reaches the outer ring. Authorize at
    // most four new disk columns per pass, sharing that budget with the
    // ordinary cursor, and publish only when every column has proof.
    size_t storageChecks=0;
    const bool superWanted=super_enabled&&m_load_radius>=Chunk_Residency::wide_min_radius(broad)&&m_surface_view_octant>=0;
    const bool macroWanted=superWanted&&extended&&Chunk_Residency::macro_surface_enabled()&&m_load_radius>=32;
    const bool bulkMacro=macroWanted&&Chunk_Residency::bulk_macro_enabled();
    static thread_local struct Wide_View {
        uint64_t owner=0,generation=0;int x=0,z=0,radius=0,octant=-1,floor=0;
        Chunk_Residency::Wide_Region_Order order,macro;
        std::chrono::steady_clock::time_point macroAfter{};
    } wideView;
    if(superWanted&&(wideView.owner!=m_chunk_lookup_identity||wideView.generation!=m_generation_id||
        wideView.x!=columns.x||wideView.z!=columns.z||wideView.radius!=columns.r||
        wideView.octant!=m_surface_view_octant||wideView.floor!=proxyFloor)){
        const auto now=std::chrono::steady_clock::now();
        const bool cameraTurn=wideView.owner==m_chunk_lookup_identity&&wideView.generation==m_generation_id&&
            wideView.octant>=0&&wideView.octant!=m_surface_view_octant;
        // A turn must not wait behind the old distant macro footprint.
        // Discard only behind-view visual hints; immutable sample cache,
        // saved proof, exact residency and front/side terrain stay intact.
        if(cameraTurn&&macroWanted&&!bulkMacro){
            const auto dropped=std::erase_if(m_surface_preview_tiles,[&](const auto& t){
                return t.span==8&&rank(t.x,t.z,8)==0;
            });
            if(dropped){m_surface_preview_dirty=true;if(Mesh_Trace::on())Mesh_Trace::event("org_surface_macro_turn_retire",dropped);}
        }
        const auto macroAfter=cameraTurn&&!bulkMacro?now+std::chrono::milliseconds(1500):
            std::max(now,wideView.owner==m_chunk_lookup_identity&&wideView.generation==m_generation_id?wideView.macroAfter:now);
        wideView={m_chunk_lookup_identity,m_generation_id,columns.x,columns.z,columns.r,m_surface_view_octant,proxyFloor,
            Chunk_Residency::wide_region_order(columns,m_surface_view_octant,proxyFloor,broad,4,middle),
            macroWanted?Chunk_Residency::wide_region_order(columns,m_surface_view_octant,proxyFloor,true,8,false,bulkMacro):Chunk_Residency::Wide_Region_Order{},macroAfter};
    }
    const size_t superLimit=superWanted?wideView.order.limit(broad,m_load_radius,extended,dense):0;
    const auto countSuper=[&](){return std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
        [](const auto& t){return t.span==4;});};
    const size_t macroLimit=macroWanted?std::min<size_t>(bulkMacro?32:8,wideView.macro.count):0;
    const auto countMacro=[&](){return std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
        [](const auto& t){return t.span==8;});};
    const auto wideReserve=[&](){
        // An existing macro occupies the surface of four wide tiles. Do
        // not reserve four nonexistent wide replacements after merging it;
        // use the reclaimed slots for actual remaining visible terrain.
        const size_t equivalent=size_t(countSuper())+4u*size_t(countMacro());
        return std::min<size_t>(broad?limit/8:4,superLimit-std::min(superLimit,equivalent))+
            std::min<size_t>(2,macroLimit-std::min<size_t>(macroLimit,size_t(countMacro())));
    };
    // A short, independently scheduled front bridge connects the exact ring
    // to the middle horizon. Admit only proven columns, never the entire
    // parent on the strength of a partial proof. Existing fine coverage
    // must be preserved; at capacity trade at most one remote fine slot.
    if(nearBridge){
        static thread_local struct Bridge_Order {
            uint64_t owner=0,generation=0;int x=0,z=0,radius=0,octant=-1,floor=0;
            size_t at=0;Chunk_Residency::Wide_Region_Order order;
        } bridge;
        if(bridge.owner!=m_chunk_lookup_identity||bridge.generation!=m_generation_id||
            bridge.x!=columns.x||bridge.z!=columns.z||bridge.radius!=columns.r||
            bridge.octant!=m_surface_view_octant||bridge.floor!=proxyFloor){
            bridge={m_chunk_lookup_identity,m_generation_id,columns.x,columns.z,columns.r,
                m_surface_view_octant,proxyFloor,0,
                Chunk_Residency::wide_region_order(columns,m_surface_view_octant,proxyFloor,true,2,true)};
        }
        const size_t bridgeCount=std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
            [&](const auto& t){return t.span==2&&distance(t.x+t.span/2,t.z+t.span/2)<uint64_t(wideNear)&&rank(t.x,t.z,2)==2;});
        if(bridgeCount<24)for(size_t probes=0;probes<std::min<size_t>(8,bridge.order.count)&&storageChecks<4;++probes){
            if(bridge.at>=bridge.order.count)bridge.at=0;
            const auto r=bridge.order.region[bridge.at++];const int bx=r.x,bz=r.z;
            const auto intersects=[&](const auto& t){return t.x<bx+2&&t.x+t.span>bx&&t.z<bz+2&&t.z+t.span>bz;};
            if(std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
                [&](const auto& t){return t.span>=2&&intersects(t);}))continue;
            auto parent=Chunk_Residency::aggregate_surface_region(bx,bz,child);if(!parent)continue;
            size_t covered=0;bool preserves=true;
            for(int dz=0;dz<2;++dz)for(int dx=0;dx<2;++dx){
                const int x=bx+dx,z=bz+dz;const auto* fine=child(x,z);
                bool allowed=eligible(x,z)&&fine&&!exactEmpty(*fine)&&!m_surface_refined_columns.contains(x,0,z);
                if(allowed){
                    if(!m_surface_verified_columns.contains(x,0,z)){
                        if(storageChecks>=4)allowed=false;
                        else ++storageChecks;
                    }
                    if(allowed)allowed=untouched(x,z);
                }
                const bool shown=std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
                    [&](const auto& t){return t.span==1&&t.contains(x,z);});
                if(!allowed){parent->exclude_column(x,z);if(shown)preserves=false;}
                else covered+=shown;
            }
            const auto visible=std::popcount(parent->coverage_mask());
            if(!preserves||visible<3||size_t(visible)<=covered)continue;
            std::optional<size_t> replace;
            if(m_surface_preview_tiles.size()+1>limit-wideReserve()+covered){
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& t=m_surface_preview_tiles[i];
                    if(t.span!=1||t.structures||intersects(t)||distance(t.x,t.z)<uint64_t(wideNear))continue;
                    if(!replace||rank(t.x,t.z,1)<rank(m_surface_preview_tiles[*replace].x,m_surface_preview_tiles[*replace].z,1)||
                       (rank(t.x,t.z,1)==rank(m_surface_preview_tiles[*replace].x,m_surface_preview_tiles[*replace].z,1)&&
                        distance(t.x,t.z)>distance(m_surface_preview_tiles[*replace].x,m_surface_preview_tiles[*replace].z)))replace=i;
                }
                if(!replace||m_surface_preview_tiles.size()>limit-wideReserve()+covered)continue;
            }
            try{
                m_surface_preview_tiles.reserve(limit);
                if(replace)m_surface_preview_tiles.erase(m_surface_preview_tiles.begin()+*replace);
                std::erase_if(m_surface_preview_tiles,[&](const auto& t){return t.span==1&&intersects(t);});
                m_surface_preview_tiles.push_back(std::move(*parent));m_surface_preview_dirty=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_near_bridge",bx,bz,visible,covered,bridgeCount);
                break;
            }catch(const std::bad_alloc&){break;}
        }
    }
    // Large landmarks may occupy the far edge of the view, while the
    // ordinary fine budget fills at its inner edge. Give an already
    // computed building column one bounded admission before plain terrain.
    // It is still subject to normal column proof and tile coverage.
    if(Chunk_Residency::structure_proxy_enabled()&&m_load_radius>=12){
        static thread_local struct Structure_Cursor {
            uint64_t owner=0,generation=0;int x=0,z=0,radius=0,octant=-1;size_t at=0;
        } landmarks;
        const auto floorIndex=size_t(2*proxyFloor-1)*size_t(2*proxyFloor-1);
        if(landmarks.owner!=m_chunk_lookup_identity||landmarks.generation!=m_generation_id||
           landmarks.x!=columns.x||landmarks.z!=columns.z||landmarks.radius!=columns.r||landmarks.octant!=m_surface_view_octant){
            landmarks={m_chunk_lookup_identity,m_generation_id,columns.x,columns.z,columns.r,m_surface_view_octant,
                size_t(2*columns.r-1)*size_t(2*columns.r-1)};
        }
        const auto dedicated=std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
            [](const auto& t){return t.span==1&&bool(t.structures);});
        for(size_t probes=0;probes<32&&storageChecks<4;++probes){
            if(landmarks.at<floorIndex||landmarks.at>=columns.size())landmarks.at=floorIndex;
            auto [x,z]=columns.facing_at(landmarks.at++,m_surface_view_octant);
            if(!eligible(x,z)||m_surface_refined_columns.contains(x,0,z))continue;
            const auto* t=child(x,z);
            if(!t||!t->structures||exactEmpty(*t))continue;
            const int desired=rank(x,z,1);if(m_surface_view_octant>=0&&desired==0)continue;
            if(std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
                [&](const auto& q){return q.contains(x,z);}))continue;
            const size_t available=limit-wideReserve();
            std::optional<size_t> replace;
            if(dedicated>=8||m_surface_preview_tiles.size()>=available){
                int best=3;uint64_t far=0;
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& q=m_surface_preview_tiles[i];if(q.span!=1)continue;
                    const int qr=rank(q.x,q.z,1);
                    if(q.structures&&(qr>=desired||dedicated<8))continue;
                    if(!q.structures&&dedicated>=8)continue;
                    if(qr>desired)continue;
                    const auto dist=distance(q.x,q.z);
                    if(!replace||qr<best||(qr==best&&dist>far)){replace=i;best=qr;far=dist;}
                }
                if(!replace)continue;
            }
            if(!m_surface_verified_columns.contains(x,0,z))++storageChecks;
            if(!untouched(x,z))continue;
            try{
                if(replace)m_surface_preview_tiles[*replace]=*t;
                else{m_surface_preview_tiles.reserve(limit);m_surface_preview_tiles.push_back(*t);}
                m_surface_preview_dirty=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_structure_admit",x,z,m_surface_preview_tiles.size());
                break;
            }catch(const std::bad_alloc&){break;}
        }
    }
    // The sampling halo is still mandatory for seams, but an unrelated
    // saved/modified/unknown column must not prevent its neighbors being
    // published. Only individually proven columns are in the visible mask.
    // The admission is atomic with respect to existing child coverage.
    const bool maskedWide=Chunk_Residency::masked_wide_enabled();
    const auto partialWideProof=[&](int bx,int bz,int span,int minDistance,size_t proofLimit)->uint64_t{
        uint64_t mask=0,unresolved=0,required=0;
        for(const auto& t:m_surface_preview_tiles){
            if(t.x>=bx+span||t.x+t.span<=bx||t.z>=bz+span||t.z+t.span<=bz)continue;
            for(int dz=0;dz<t.span;++dz)for(int dx=0;dx<t.span;++dx){
                const int x=t.x+dx,z=t.z+dz;
                if(t.contains(x,z)&&x>=bx&&z>=bz&&x<bx+span&&z<bz+span)
                    required|=uint64_t{1}<<((z-bz)*span+x-bx);
            }
        }
        for(int dz=0;dz<span;++dz)for(int dx=0;dx<span;++dx){
            const int x=bx+dx,z=bz+dz;const auto bit=uint64_t{1}<<(dz*span+dx);
            if(!eligible(x,z)||distance(x,z)<uint64_t(minDistance)||m_surface_refined_columns.contains(x,0,z))continue;
            const auto* f=child(x,z);if(!f||exactEmpty(*f))continue;
            if(m_surface_verified_columns.contains(x,0,z)){
                if(untouched(x,z))mask|=bit;
            }else unresolved|=bit;
        }
        const auto minimum=Chunk_Residency::masked_wide_min_columns(span);
        if(std::popcount(mask|unresolved)<minimum||(required&~(mask|unresolved)))return 0;
        // Prove existing coverage first; never discard a shown child because
        // a partial parent happens to be eligible elsewhere.
        while(unresolved&&storageChecks<proofLimit){
            const auto priority=unresolved&required;
            const int k=std::countr_zero(priority?priority:unresolved);
            const auto bit=uint64_t{1}<<k;unresolved&=~bit;++storageChecks;
            if(untouched(bx+k%span,bz+k/span))mask|=bit;
        }
        if(std::popcount(mask)<minimum||(required&~mask))return 0;
        return mask;
    };
    if(macroWanted&&!superChanged&&std::chrono::steady_clock::now()>=wideView.macroAfter){
        // One 256x256 macro tile covers sixteen 64x64 parents. It is
        // authoritative only as a visual hint: every one of its 64 columns
        // must be preview-ready, eligible, and known to have no saved edit.
        // Incomplete proofs consume at most two of this pass's four checks.
        const size_t proofLimit=std::min<size_t>(4,storageChecks+2);
        const auto macroStart=std::chrono::steady_clock::now();
        const auto beforeProof=storageChecks;
        for(size_t ri=0;ri<wideView.macro.count;++ri){
            if(ri&&std::chrono::steady_clock::now()-macroStart>=std::chrono::microseconds(150))break;
            const auto& region=wideView.macro.region[ri];const int bx=region.x,bz=region.z;
            const auto intersects=[&](const auto& t){return t.x<bx+8&&t.x+t.span>bx&&t.z<bz+8&&t.z+t.span>bz;};
            bool ok=true;size_t inside=0;
            for(const auto& t:m_surface_preview_tiles)if(intersects(t)){
                if(t.span==8||t.x<bx||t.z<bz||t.x+t.span>bx+8||t.z+t.span>bz+8){ok=false;break;}++inside;
            }
            if(!ok)continue;
            std::optional<size_t> replace;
            if(size_t(countMacro())>=macroLimit){
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& t=m_surface_preview_tiles[i];
                    const int facing=rank(t.x,t.z,8);
                    if(t.span==8&&facing<(bulkMacro?rank(bx,bz,8):2)&&(!t.structures||facing==0)){replace=i;break;}
                }
                if(!replace)continue;
            }
            if(m_surface_preview_tiles.size()+1>limit+inside+size_t(bool(replace))){
                if(replace)continue;
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& t=m_surface_preview_tiles[i];
                    if(t.span==1&&!t.structures&&rank(t.x,t.z,1)<(bulkMacro?rank(bx,bz,8):2)&&!intersects(t)){replace=i;break;}
                }
                if(!replace)continue;
            }
            for(int dz=0;dz<8&&ok;++dz)for(int dx=0;dx<8;++dx){
                const int x=bx+dx,z=bz+dz;
                if(!child(x,z)||(!maskedWide&&(distance(x,z)<uint64_t(Chunk_Residency::macro_near(columns.r,proxyFloor,bulkMacro))||!eligible(x,z)||
                    m_surface_refined_columns.contains(x,0,z)))){ok=false;break;}
            }
            for(int k=0;k<8&&ok;++k)
                ok=child(bx-1,bz+k)&&child(bx+8,bz+k)&&child(bx+k,bz-1)&&child(bx+k,bz+8);
            if(!ok)continue;
            uint64_t proofMask=Chunk_Residency::SurfaceTile::full_mask(8);
            if(maskedWide){
                proofMask=partialWideProof(bx,bz,8,Chunk_Residency::macro_near(columns.r,proxyFloor,bulkMacro),proofLimit);
                if(!proofMask)continue;
            }else{
            bool pending=false;
            for(int dz=0;dz<8&&ok&&!pending;++dz)for(int dx=0;dx<8;++dx){
                const int x=bx+dx,z=bz+dz;
                // Incremental proof advances only unresolved columns.
                // The verified cache is revoked on edits and disk arrivals;
                // recheck all 64 resident columns once at publication.
                if(m_surface_verified_columns.contains(x,0,z))continue;
                if(storageChecks>=proofLimit){pending=true;break;}
                ++storageChecks;
                if(!untouched(x,z)){ok=false;break;}
            }
            if(pending)break;
            if(!ok){if(storageChecks>=proofLimit)break;continue;}
            for(int dz=0;dz<8&&ok;++dz)for(int dx=0;dx<8;++dx)
                if(!m_surface_verified_columns.contains(bx+dx,0,bz+dz)||!untouched(bx+dx,bz+dz)){ok=false;break;}
            if(!ok)continue;
            }
            try{
                auto macro=Chunk_Residency::aggregate_super_surface_region(bx,bz,child,8);
                if(!macro)continue;
                macro->excludedColumns=Chunk_Residency::SurfaceTile::full_mask(8)&~proofMask;
                if(exactEmpty(*macro))continue;
                if(Mesh_Trace::on()&&macro->excludedColumns)Mesh_Trace::event("org_surface_partial_wide",bx,bz,8,std::popcount(proofMask));
                m_surface_preview_tiles.reserve(limit);
                if(replace)m_surface_preview_tiles.erase(m_surface_preview_tiles.begin()+*replace);
                std::erase_if(m_surface_preview_tiles,intersects);
                m_surface_preview_tiles.push_back(std::move(*macro));
                m_surface_preview_dirty=true;superChanged=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_macro_merge",bx,bz,m_surface_preview_tiles.size());
                break;
            }catch(const std::bad_alloc&){break;}
        }
        if(Mesh_Trace::on())Mesh_Trace::event("org_surface_macro_cost",
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-macroStart).count(),
            storageChecks-beforeProof);
    }
    if(superWanted&&!superChanged){
        // Deterministic front-band sequence, cached until view changes.
        // No extra world requests or procedural fallback on disk Unknown.
        const auto wideStart=std::chrono::steady_clock::now();
        for(size_t ri=0;ri<wideView.order.count;++ri){
            if(maskedWide&&ri&&std::chrono::steady_clock::now()-wideStart>=std::chrono::microseconds(150))break;
            const auto& region=wideView.order.region[ri];
            const int bx=region.x,bz=region.z;
            const auto intersects=[&](const auto& t){return t.x<bx+4&&t.x+t.span>bx&&t.z<bz+4&&t.z+t.span>bz;};
            if(rank(bx,bz,4)!=2)continue;
            bool ok=true;size_t inside=0;
            for(const auto& t:m_surface_preview_tiles)if(intersects(t)){
                if(t.span==4||t.x<bx||t.z<bz||t.x+t.span>bx+4||t.z+t.span>bz+4){ok=false;break;}
                ++inside;
            }
            if(!ok)continue;
            std::optional<size_t> replace;
            if(size_t(countSuper())>=superLimit){
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& t=m_surface_preview_tiles[i];
                    if(t.span==4&&rank(t.x,t.z,4)<2){replace=i;break;}
                }
                if(!replace)continue;
            }
            if(m_surface_preview_tiles.size()+1>limit+inside+size_t(bool(replace))){
                if(!broad||replace)continue;
                for(size_t i=0;i<m_surface_preview_tiles.size();++i){
                    const auto& t=m_surface_preview_tiles[i];
                    if(t.span==1&&!t.structures&&rank(t.x,t.z,1)<2&&!intersects(t)){replace=i;break;}
                }
                if(!replace)continue;
            }
            for(int dz=0;dz<4&&ok;++dz)for(int dx=0;dx<4;++dx){
                const int x=bx+dx,z=bz+dz;
                if(!child(x,z)||(!maskedWide&&(distance(x,z)<uint64_t(wideNear)||!eligible(x,z)||m_surface_refined_columns.contains(x,0,z)))){
                    ok=false;break;
                }
            }
            // Need all cross-halo samples, including at a window edge.
            for(int k=0;k<4&&ok;++k)
                ok=child(bx-1,bz+k)&&child(bx+4,bz+k)&&child(bx+k,bz-1)&&child(bx+k,bz+4);
            if(!ok)continue;
            uint64_t proofMask=Chunk_Residency::SurfaceTile::full_mask(4);
            if(maskedWide){
                proofMask=partialWideProof(bx,bz,4,wideNear,4);
                if(!proofMask)continue;
            }else{
            bool pending=false;
            for(int dz=0;dz<4&&ok&&!pending;++dz)for(int dx=0;dx<4;++dx){
                const int x=bx+dx,z=bz+dz;
                if(!m_surface_verified_columns.contains(x,0,z)){
                    if(storageChecks>=4){pending=true;break;}
                    ++storageChecks;
                }
                if(!untouched(x,z)){ok=false;break;}
            }
            if(pending){if(Mesh_Trace::on())Mesh_Trace::event("org_surface_super_proof_pending",bx,bz,storageChecks);break;}
            if(!ok){if(storageChecks>=4)break;continue;}
            }
            try{
                auto super=Chunk_Residency::aggregate_super_surface_region(bx,bz,child);
                if(!super)continue;
                super->excludedColumns=Chunk_Residency::SurfaceTile::full_mask(4)&~proofMask;
                if(exactEmpty(*super))continue;
                if(Mesh_Trace::on()&&super->excludedColumns)Mesh_Trace::event("org_surface_partial_wide",bx,bz,4,std::popcount(proofMask));
                m_surface_preview_tiles.reserve(limit);
                if(replace){if(Mesh_Trace::on()){const auto& old=m_surface_preview_tiles[*replace];Mesh_Trace::event("org_proxy_drop_rebalance",old.x,old.z,old.span);}m_surface_preview_tiles.erase(m_surface_preview_tiles.begin()+*replace);}
                std::erase_if(m_surface_preview_tiles,intersects);
                m_surface_preview_tiles.push_back(std::move(*super));
                m_surface_preview_dirty=true;superChanged=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_super_merge",bx,bz,m_surface_preview_tiles.size());
                break;
            }catch(const std::bad_alloc&){break;}
        }
    }
    // Reserve at most the missing four wide slots. Regular fine/parent
    // geometry still has at least 60 slots and can be prioritized as before.
    const size_t fillLimit=limit-wideReserve();
    if(m_surface_view_octant>=0&&m_surface_preview_tiles.empty()&&m_surface_lane->preferFirstPublication())m_surface_preview_cursor=0;
    const bool rebalance=m_surface_view_octant>=0&&std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
        [&](const auto& t){return rank(t.x,t.z,t.span)<2;});
    for(size_t probes=0;probes<32&&storageChecks<4&&
        (m_surface_preview_tiles.size()<fillLimit||(rebalance&&replacements<2))&&columns.size();++probes){
        const size_t first=size_t(2*proxyFloor-1)*size_t(2*proxyFloor-1);
        if(m_surface_preview_cursor<first||m_surface_preview_cursor>=columns.size())m_surface_preview_cursor=first;
        const auto [x,z]=columns.facing_at(m_surface_preview_cursor++,m_surface_view_octant);
        if(!eligible(x,z)||m_surface_refined_columns.contains(x,0,z)||!child(x,z))continue;
        const int bx=x-((x%2+2)%2),bz=z-((z%2+2)%2);
        const auto parents=std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
            [](const auto& t){return t.span==2;});
        const int parentLimit=broad?int(limit*3/8):16;
        const auto oldParent=parents>=parentLimit?victim(bx,bz,2):std::optional<size_t>{};
        if((parents<parentLimit||oldParent)&&coarseWanted(bx,bz)&&
           std::none_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
               [&](const auto& t){return t.span>=2&&t.x<bx+2&&t.x+t.span>bx&&t.z<bz+2&&t.z+t.span>bz;})&&
           std::none_of(m_surface_parent_refused.begin(),m_surface_parent_refused.end(),
               [&](const auto& p){return p.x==bx&&p.y==bz;})){
            if(auto coarse=Chunk_Residency::aggregate_surface_region(bx,bz,child);coarse&&!exactEmpty(*coarse)){
                size_t need=0;
                for(int dz=0;dz<2;++dz)for(int dx=0;dx<2;++dx)
                    need+=!m_surface_verified_columns.contains(bx+dx,0,bz+dz);
                // Keep progress across owner passes when a wider tile has
                // already used part of the disk-proof budget. Do not block
                // this cursor behind a four-column proof that can never fit.
                if(!nearBridge&&need>4-storageChecks){--m_surface_preview_cursor;break;}
                bool ok=true,pending=false;
                for(int dz=0;dz<2&&ok&&!pending;++dz)for(int dx=0;dx<2;++dx){
                    if(!m_surface_verified_columns.contains(bx+dx,0,bz+dz)){
                        if(storageChecks>=4){pending=true;break;}
                        ++storageChecks;
                    }
                    if(!untouched(bx+dx,bz+dz)){ok=false;break;}
                }
                if(pending){
                    if(Mesh_Trace::on())Mesh_Trace::event("org_surface_parent_proof_pending",bx,bz,storageChecks);
                    --m_surface_preview_cursor;break;
                }
                if(ok){
                    const auto replacedFine=std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
                        [&](const auto& t){return t.span==1&&coarse->contains(t.x,t.z);});
                    if(m_surface_preview_tiles.size()+1>fillLimit+size_t(replacedFine)+size_t(bool(oldParent)))continue;
                    try{
                        m_surface_preview_tiles.reserve(limit);
                        if(oldParent){m_surface_preview_tiles.erase(m_surface_preview_tiles.begin()+*oldParent);++replacements;}
                        std::erase_if(m_surface_preview_tiles,[&](const auto& t){return t.span==1&&coarse->contains(t.x,t.z);});
                        m_surface_preview_tiles.push_back(*coarse);m_surface_preview_dirty=true;
                        continue;
                    }catch(const std::bad_alloc&){}
                }else if(m_surface_parent_refused.size()<64){
                    try{m_surface_parent_refused.push_back({bx,bz});}catch(const std::bad_alloc&){}
                }
            }
        }
        if(storageChecks>=4)break;
        const bool fullFine=std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
            [](const auto& t){return t.span==1;})>=48||m_surface_preview_tiles.size()>=fillLimit;
        const auto oldFine=fullFine?victim(x,z,1):std::optional<size_t>{};
        if(fullFine&&!oldFine)continue;
        if(std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
            [&](const auto& t){return t.contains(x,z);}))continue;
        const auto* tile=child(x,z);
        if(!tile||exactEmpty(*tile))continue;
        storageChecks+=!m_surface_verified_columns.contains(x,0,z);
        if(!untouched(x,z))continue;
        try{
            m_surface_preview_tiles.reserve(limit);
            if(oldFine){m_surface_preview_tiles[*oldFine]=*tile;++replacements;}
            else m_surface_preview_tiles.push_back(*tile);
            m_surface_preview_dirty=true;
        }catch(const std::bad_alloc&){break;}
    }
    // Merge already authorised 2x2 parents into one 4x4 region. No new
    // disk proof scan or data requests are issued here. Bound it to four
    // super tiles and one change per owner pass; insufficient proof retains
    // the existing smaller regions, never publishes an approximation over an edit.
    if(superWanted&&!superChanged&&size_t(countSuper())<superLimit){
        for(size_t i=0;i<m_surface_preview_tiles.size();++i){
            const auto p=m_surface_preview_tiles[i];
            if(p.span!=2)continue;
            const int bx=p.x-((p.x%4+4)%4),bz=p.z-((p.z%4+4)%4);
            uint8_t covered=0;
            for(const auto& t:m_surface_preview_tiles)if(t.span==2&&t.coverage_mask()==0xf&&t.x>=bx&&t.x<bx+4&&t.z>=bz&&t.z<bz+4)
                covered|=uint8_t(1u<<((t.z-bz)/2*2+(t.x-bx)/2));
            if(covered!=15||(broad&&rank(bx,bz,4)!=2))continue;
            bool allowed=true;
            // Existing parents must be the only coverage inside the region.
            for(const auto& t:m_surface_preview_tiles)if(t.span!=2&&
                t.x<bx+4&&t.x+t.span>bx&&t.z<bz+4&&t.z+t.span>bz){allowed=false;break;}
            for(int dz=0;dz<4&&allowed;++dz)for(int dx=0;dx<4;++dx){
                const int x=bx+dx,z=bz+dz;
                if(!eligible(x,z)||distance(x,z)<uint64_t(broad?wideNear:18)||m_surface_refined_columns.contains(x,0,z)||
                   !m_surface_verified_columns.contains(x,0,z)){allowed=false;break;}
            }
            if(!allowed)continue;
            try{
                auto super=Chunk_Residency::aggregate_super_surface_region(bx,bz,child);
                if(!super||exactEmpty(*super))continue;
                // Capacity cannot shrink across erase/push; after successful
                // aggregation no allocation or half-published replacement.
                std::erase_if(m_surface_preview_tiles,[&](const auto& t){return t.span==2&&super->contains(t.x,t.z);});
                m_surface_preview_tiles.push_back(std::move(*super));
                m_surface_preview_dirty=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_surface_super_merge",bx,bz,m_surface_preview_tiles.size());
                break;
            }catch(const std::bad_alloc&){}
        }
    }
    // Fill holes of a published parent only with existing, individually
    // proven evidence. Fine tiles admitted above take precedence. This does
    // not request disk work, add slots, or promote approximate data.
    if(Chunk_Residency::refill_wide_enabled()&&Chunk_Residency::surface_column_retain_enabled()&&
       !m_surface_preview_tiles.empty()){
        static thread_local struct Refill_Cursor {
            uint64_t owner=0,generation=0;size_t tile=0;
        } refill;
        if(refill.owner!=m_chunk_lookup_identity||refill.generation!=m_generation_id)
            refill={m_chunk_lookup_identity,m_generation_id,0};
        size_t masked=0,checks=0;
        const auto start=std::chrono::steady_clock::now();
        for(size_t probes=0;probes<std::min<size_t>(16,m_surface_preview_tiles.size())&&masked<2&&checks<8;++probes){
            if(probes&&std::chrono::steady_clock::now()-start>=std::chrono::microseconds(100))break;
            if(refill.tile>=m_surface_preview_tiles.size())refill.tile=0;
            auto& t=m_surface_preview_tiles[refill.tile++];
            if(t.span<2||!t.excludedColumns)continue;
            ++masked;
            auto missing=Chunk_Residency::SurfaceTile::full_mask(t.span)&~t.coverage_mask();
            const int floor=t.span==8?Chunk_Residency::macro_near(m_load_radius,proxyFloor,bulkMacro):
                t.span==4?wideNear:nearBridge?proxyFloor:parentNear;
            size_t restored=0;
            while(missing&&checks<8){
                const int k=std::countr_zero(missing);const uint64_t bit=uint64_t{1}<<k;missing&=~bit;
                const int x=t.x+k%t.span,z=t.z+k/t.span;
                if(!eligible(x,z)||distance(x,z)<uint64_t(floor)||
                    !m_surface_verified_columns.contains(x,0,z)||m_surface_refined_columns.contains(x,0,z)||
                    !child(x,z))continue;
                if(std::any_of(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),
                    [&](const auto& other){return &other!=&t&&other.contains(x,z);}))continue;
                ++checks;
                if(!untouched(x,z))continue;
                auto only=t;only.excludedColumns=Chunk_Residency::SurfaceTile::full_mask(t.span)&~bit;
                if(exactEmpty(only)||exactEmpty(*child(x,z)))continue;
                t.excludedColumns&=~bit;++restored;m_surface_preview_dirty=true;
            }
            if(restored&&Mesh_Trace::on())Mesh_Trace::event("org_surface_refill_wide",t.x,t.z,t.span,restored,std::popcount(t.coverage_mask()));
        }
    }
    if(replacements&&Mesh_Trace::on())Mesh_Trace::event("org_surface_view_rebalance",replacements,m_surface_view_octant,m_surface_preview_tiles.size());
    if(m_surface_preview_dirty){
        try{
            auto frame=std::make_shared<Chunk_Residency::SurfaceFrame>();
            frame->revision=++m_surface_preview_revision;
            frame->dimension=int(m_world_generator->get_dimension_id());
            frame->tiles=m_surface_preview_tiles;
            m_surface_preview_frame=std::move(frame);m_surface_preview_dirty=false;
            if(Mesh_Trace::on()){
                Mesh_Trace::event("org_surface_preview_tiles",m_surface_preview_tiles.size(),m_surface_preview_revision,
                    std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),[](const auto& t){return t.span==2;}),
                    std::count_if(m_surface_preview_tiles.begin(),m_surface_preview_tiles.end(),[](const auto& t){return t.span==4;}));
                size_t fronts=0,footprint=0,midFront=0;std::array<size_t,5> bands{};
                for(const auto& t:m_surface_preview_tiles){
                    footprint+=std::popcount(t.coverage_mask());
                    for(int dz=0;dz<t.span;++dz)for(int dx=0;dx<t.span;++dx)
                        if(t.contains(t.x+dx,t.z+dz)&&rank(t.x+dx,t.z+dz,1)==2){
                            ++fronts;const auto d=distance(t.x+dx,t.z+dz);
                            midFront+=d<8;
                            ++bands[d<8?0:d<12?1:d<16?2:d<24?3:4];
                        }
                }
                Mesh_Trace::event("org_surface_front_cols",fronts,footprint,m_surface_preview_tiles.size(),
                    m_surface_view_octant,m_load_radius,m_surface_preview_revision);
                Mesh_Trace::event("org_surface_bridge_cols",midFront,proxyFloor,m_surface_preview_revision);
                Mesh_Trace::event("org_surface_front_bands",bands[0],bands[1],bands[2],bands[3],bands[4],m_surface_view_octant);
                if(countMacro())Mesh_Trace::event("org_surface_macro_tiles",countMacro(),m_surface_preview_revision);
            }
        }catch(const std::bad_alloc&){m_surface_preview_frame.reset();}
    }
}

// Independent, bounded GPU-only admission. This intentionally runs every
// player update even when all CPU worker slots are full. Saved player data
// stays on CPU; proven procedural snapshots can be restored on GPU.
void Chunk_Manager::pump_gpu_visual_streaming() {
    // GPU-only generation still needs CPU preparation and shared RAM.
    // Completion/retirement queues are drained separately from admission.
    if(m_mesh_work_budget.generation_capacity(1) == 0) return;
    if(!m_vulkan_primary || !m_gpu_generation_producer || capture_active() ||
       m_gpu_visual_backlog.empty() || m_stop_workers) return;
    // A renderer can exist even when the selected generator has no certified
    // GPU-owned worldgen path (notably V9). Do not spend time on visual
    // worldgen hints that this producer cannot possibly admit.
    auto supported=m_gpu_visual_backlog.height_mask();
    while(supported && !m_world_generator->hybrid_gpu_level_supported(Chunk_Residency::first(supported)))
        supported&=supported-1;
    if(!supported)return;
    const auto now=std::chrono::steady_clock::now();
    if(now < m_next_gpu_visual_retry) return;
    const auto region=m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder);
    if(!region) {
        m_next_gpu_visual_retry=now+std::chrono::milliseconds(100);
        return;
    }
    const bool surfaceGpu=prepare_surface_hints(false);
    Gpu_World_Streaming::Budget gpu_budget;
    size_t scanned=0, storageChecks=0;
    // Bound both expensive filesystem/claim checks AND cheap skips. At high
    // visual radii the list can contain >10K entries; never scan all in a tick.
    const auto limits=Chunk_Residency::Admission::limits(m_mesh_work_budget.pressure(),0,m_stream_forecast);
    while(gpu_budget.available() && limits.can_probe(scanned,gpu_budget) && storageChecks<limits.gpu_checks &&
          m_gpu_visual_cursor<m_gpu_visual_backlog.size()) {
        const bool fair=GpuVisualScanPolicy::fairProbe(m_gpu_visual_probe_counter++);
        size_t& cursor=fair ? m_gpu_visual_fair_cursor : m_gpu_visual_cursor;
        if(fair && cursor>=m_gpu_visual_backlog.size()) cursor=0;
        Chunk_Residency::Surface_Lane::Candidate hint;
        const bool useSurface=!fair&&surfaceGpu&&
            m_surface_lane->peek(m_gpu_visual_backlog.height_mask(),hint);
        const glm::ivec3 p=useSurface?glm::ivec3{hint.x,hint.y,hint.z}:m_gpu_visual_backlog.at(cursor,fair);
        const auto advance=[&]{if(useSurface)m_surface_lane->consume();else ++cursor;};
        ++scanned;
        if(!gpu_generation_candidate(p) || m_chunks.contains(p.x,p.y,p.z) ||
           m_requested_chunks.contains(p.x,p.y,p.z) || cpu_generation_excluded(p)) {
            advance();
            continue;
        }
        // Saved/legacy skips also cost storage lookups, even if offer() is never reached.
        ++storageChecks;
        // Saved modifications must stay authoritative even in the far ring.
        if(m_chunk_io->try_has_saved(region,Region_File::Key{p.x,p.y,p.z}) &&
           !m_chunk_io->try_confirm_recovery_snapshot(region,{p.x,p.y,p.z})) {
            advance();
            continue;
        }
        const auto legacy=m_legacy_index.presence({p.x,p.y,p.z});
        if(legacy==Chunk_Residency::Legacy_Index::Presence::Pending ||
           legacy==Chunk_Residency::Legacy_Index::Presence::Unknown) {
            m_next_gpu_visual_retry=now+std::chrono::milliseconds(100);
            break; // absence has not been proved; keep the position
        }
        if(legacy==Chunk_Residency::Legacy_Index::Presence::Present) {advance();continue;}
        const auto admitted=gpu_budget.admissions;
        const auto checked=gpu_budget.checks;
        offer_gpu_generation(p,gpu_budget);
        if(gpu_budget.admissions>admitted || cpu_generation_excluded(p)) {
            if(useSurface && gpu_budget.admissions>admitted && Mesh_Trace::on())
                Mesh_Trace::point("org_surface_offer",p);
            advance();
            m_next_gpu_visual_retry={};
        } else if(gpu_budget.checks==checked) {
            // Rejected by a permanent guard, not by the bounded producer.
            advance();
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
    const auto region=m_gpu_persistence_region;
    const bool restore=m_chunk_io->try_confirm_recovery_snapshot(region,{position.x,position.y,position.z});
    const auto claim=claim_gpu_chunk(position,dimension,restore);
    if (!claim) return;
    m_gpu_chunk_claims.at(position).policy=true;
    bool accepted=false;
    try {
        accepted=m_gpu_generation_producer->offer(Gpu_Generation_Request{position,dimension,claim,m_generation_id,restore?region:nullptr});
    } catch (...) {
        // The callback only queues work; even a partially queued request
        // cannot publish after its unbound claim is revoked below.
    }
    if (accepted) { ++budget.admissions; return; }
    // Unlike an asynchronous cancellation, this job is STILL in the CPU
    // batch. No backlog reset is necessary. Never erase a bound claim.
    const auto it=m_gpu_chunk_claims.find(position);
    if (it!=m_gpu_chunk_claims.end() && it->second.serial==claim && !it->second.bound) {
        m_gpu_claim_read_view->revoke(position.x,position.y,position.z,claim);
        m_gpu_chunk_claims.erase(it);
    }
}

uint64_t Chunk_Manager::claim_gpu_chunk(const glm::ivec3& position, Dimension_Id dimension, bool restore) {
    if (!m_world_generator || m_world_generator->get_dimension_id()!=dimension ||
        m_gpu_chunk_claims.size()>=k_max_gpu_chunk_claims || cpu_generation_excluded(position) ||
        !promotion_eligible(position,0,restore)) return 0;
    const uint64_t claim=allocate_promotion_ticket();
    if (!claim) return 0;
    // Foreign authority may replace a previously observed CPU layer.
    // Never let its old roof summary stand in for the new GPU state.
    m_light_system.discard_evicted_roof(position.x,position.y,position.z);
    m_gpu_chunk_claims.emplace(position,Gpu_Chunk_Claim{claim,false,false,restore});
    if(!m_gpu_claim_read_view->grant(position.x,position.y,position.z,claim,m_generation_id)) {
        // A failed mirror insertion must not produce a GPU-usable claim.
        m_gpu_chunk_claims.erase(position);
        return 0;
    }
    return claim;
}

bool Chunk_Manager::gpu_chunk_claim_current(const glm::ivec3& position,uint64_t claim) const {
    const auto it=m_gpu_chunk_claims.find(position);
    return claim && it!=m_gpu_chunk_claims.end() && it->second.serial==claim;
}

size_t Chunk_Manager::drain_gpu_persistence_regions(bool closing) {
    return m_gpu_persistence_region_inbox.drain([this](const auto& r)->std::shared_ptr<Region_File> {
        const glm::ivec3 position{r.x,r.y,r.z};
        if (!m_promotion_tracking_safe || !m_promotion_storage_bound || !m_world_generator ||
            m_world_generator->get_dimension_id()!=static_cast<Dimension_Id>(r.dimension) ||
            !gpu_chunk_claim_current(position,r.claim) || !m_gpu_chunk_claims.at(position).bound ||
            promotion_reserved(position)) return {};
        return m_gpu_persistence_region;
    },closing);
}

bool Chunk_Manager::bind_gpu_chunk_claim(const glm::ivec3& position,Dimension_Id dimension,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || !m_world_generator ||
        m_world_generator->get_dimension_id()!=dimension || m_gpu_chunk_claims.at(position).bound ||
        (m_gpu_chunk_claims.at(position).policy && !gpu_generation_candidate(position)) ||
        !promotion_eligible(position,0,m_gpu_chunk_claims.at(position).restore)) return false;
    m_gpu_chunk_claims.at(position).bound=true;
    return true;
}

size_t Chunk_Manager::drain_gpu_claim_publications(bool closing) {
    drain_gpu_generation_stop(closing); // also serviced while paused and at detach
    return m_gpu_claim_publication_inbox.drain(m_generation_id,
        [this](const auto& r) {
            return bind_gpu_chunk_claim({r.x,r.y,r.z},static_cast<Dimension_Id>(r.dimension),r.claim);
        },[this](const auto& r,bool bound) {
            const glm::ivec3 position{r.x,r.y,r.z};
            if(!gpu_chunk_claim_current(position,r.claim))return true;
            // For an unsuccessful duplicate bind, never release a previously
            // bound source. Its normal GPU retirement owns that responsibility.
            if(!bound && m_gpu_chunk_claims.at(position).bound)return true;
            return bound ? release_gpu_chunk_claim(position,r.claim)
                         : cancel_gpu_chunk_claim(position,r.claim);
        },closing);
}

bool Chunk_Manager::defer_gpu_chunk_claim_cancel(const glm::ivec3& position,uint64_t claim,uint64_t generation) {
    // It is safe to call this method from a Vulkan worker. In particular, do
    // not inspect m_generation_id or m_gpu_chunk_claims on the sending thread.
    return m_gpu_claim_cancel_inbox.submit(position.x,position.y,position.z,claim,generation);
}

size_t Chunk_Manager::drain_deferred_gpu_claim_cancels(bool world_transition) {
    // On allocation failure a destructor-side cancellation cannot enqueue.
    // Safely revoke EVERY unbound GPU claim on the world-owner thread; never
    // touch a bound source awaiting confirmed GPU retirement/persistence.
    if(m_gpu_claim_cancel_inbox.take_emergency_prune()) {
        for(auto it=m_gpu_chunk_claims.begin();it!=m_gpu_chunk_claims.end();) {
            if(!it->second.bound) {
                m_gpu_claim_read_view->revoke(it->first.x,it->first.y,it->first.z,it->second.serial);
                it=m_gpu_chunk_claims.erase(it);
            }
            else ++it;
        }
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
    size_t canceled=0;
    const auto apply=[&](const OptiCraft::Gpu_Claim_Cancel_Inbox::Request& r) {
        // The world can have been reloaded while the Vulkan owner was draining.
        // A stale ticket MUST NOT revoke a new world or an already-bound claim.
        if(r.generation==m_generation_id &&
           cancel_gpu_chunk_claim({r.x,r.y,r.z},r.claim)) ++canceled;
    };
    if(world_transition) {
        // Explicit world transition is a barrier, not a gameplay tick.
        const auto all=m_gpu_claim_cancel_inbox.take_all();
        for(const auto& [ticket,r]:all)apply(r);
    } else {
        const auto slice=m_gpu_claim_cancel_inbox.take_for_tick();
        for(size_t i=0;i<slice.count;++i)apply(slice.items[i]);
    }
    return canceled;
}

bool Chunk_Manager::cancel_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || m_gpu_chunk_claims.at(position).bound) return false;
    const bool restore=m_gpu_chunk_claims.at(position).restore;
    m_gpu_claim_read_view->revoke(position.x,position.y,position.z,claim);
    m_gpu_chunk_claims.erase(position);
    if(restore && !m_chunk_io->try_confirm_recovery_snapshot(m_gpu_persistence_region,{position.x,position.y,position.z})) {
        m_column_backlog_generation=0;m_load_backlog=true;
    }
    // GPU-only cancellations are normal backpressure/eviction events, not a
    // CPU loading policy change. Rebuilding the entire rectangular CPU/GPU
    // worklist here can re-sort >100K sections for every failed GPU request.
    // Hand work back in the CPU/guard zone or when far GPU generation stopped.
    const auto zone=Gpu_World_Streaming::zone(gpu_world_window_owner(),position.x,position.y,position.z);
    if(zone==Gpu_World_Streaming::Zone::Cpu || zone==Gpu_World_Streaming::Zone::Guard ||
       (zone==Gpu_World_Streaming::Zone::Gpu && !gpu_generation_candidate(position))){
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
    return true;
}

size_t Chunk_Manager::drain_retired_gpu_chunk_releases(bool closing) {
    // Only one world-owner drain. A blocked release remains queued, including
    // during teardown: never spin indefinitely on an outstanding promotion.
    size_t remaining=m_gpu_claim_read_view->pending_retirements();
    if(!closing)remaining=std::min(remaining,OptiCraft::Gpu_Claim_Read_View::retirement_budget);
    size_t released=0;
    while(remaining){
        const auto batch=m_gpu_claim_read_view->retirement_batch(remaining);
        if(!batch.count)break;
        remaining-=batch.count;
        for(size_t i=0;i<batch.count;++i){
            const auto& r=batch.items[i];
            if(r.generation==m_generation_id &&
               release_gpu_chunk_claim({r.position.x,r.position.y,r.position.z},r.claim))++released;
        }
    }
    return released;
}

bool Chunk_Manager::release_gpu_chunk_claim(const glm::ivec3& position,uint64_t claim) {
    if (!gpu_chunk_claim_current(position,claim) || !m_gpu_chunk_claims.at(position).bound ||
        promotion_reserved(position)) return false;
    m_gpu_claim_read_view->revoke(position.x,position.y,position.z,claim);
    m_gpu_chunk_claims.erase(position);
    // A far-only resident release is handled by the bounded GPU worklist.
    // When the accelerator is disabled, visible far positions also need CPU jobs.
    const auto zone=Gpu_World_Streaming::zone(gpu_world_window_owner(),position.x,position.y,position.z);
    if(zone==Gpu_World_Streaming::Zone::Cpu || zone==Gpu_World_Streaming::Zone::Guard ||
       zone==Gpu_World_Streaming::Zone::Gpu){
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
    if (free==m_promotions.end() || !promotion_eligible(position,claim)) return 0;
    const uint64_t ticket=allocate_promotion_ticket();
    if (!ticket || !m_gpu_promotion_cancel_inbox.track(ticket)) return 0;
    *free={ticket,position,claim};
    return ticket;
}

bool Chunk_Manager::cancel_gpu_chunk_promotion(uint64_t ticket) {
    if (!ticket) return false;
    for(auto& p:m_promotions) if (p.ticket==ticket) {
        m_gpu_promotion_request_inbox.invalidate(ticket);
        m_gpu_promotion_commit_inbox.invalidate(ticket);
        m_gpu_promotion_cancel_inbox.forget(ticket);
        p={};
        // The backlog may already have skipped this coordinate. Replan even
        // if the camera does not move, so CPU fallback can request it again.
        m_column_backlog_generation=0;
        m_load_backlog=true;
        return true;
    }
    return false;
}

size_t Chunk_Manager::drain_gpu_chunk_promotion_cancels() {
    size_t canceled=0;
    for(const auto ticket:m_gpu_promotion_cancel_inbox.pending())
        if(ticket && cancel_gpu_chunk_promotion(ticket))++canceled;
    return canceled;
}

size_t Chunk_Manager::drain_gpu_promotion_requests(bool closing) {
    return m_gpu_promotion_request_inbox.drain([this](const auto& r){
        return reserve_gpu_chunk_promotion({r.x,r.y,r.z},static_cast<Dimension_Id>(r.dimension),r.claim);
    },[this](uint64_t ticket){cancel_gpu_chunk_promotion(ticket);},closing);
}

void Chunk_Manager::cancel_all_gpu_promotions() {
    m_gpu_promotion_request_inbox.reset();
    m_gpu_promotion_commit_inbox.reset();
    m_gpu_persistence_region_inbox.reset();
    for(auto& p:m_promotions) if (p.ticket) cancel_gpu_chunk_promotion(p.ticket);
}

size_t Chunk_Manager::drain_gpu_promotion_commits(bool closing) {
    using Outcome=OptiCraft::Gpu_Promotion_Commit_Inbox::Apply_Result;
    if (!closing && !resume_chunk_arrival()) return 0;
    return m_gpu_promotion_commit_inbox.drain([this](const auto& r){
        const glm::ivec3 p{r.x,r.y,r.z};
        const auto reservation=std::find_if(m_promotions.begin(),m_promotions.end(),[&](const auto& v){
            return v.ticket==r.ticket && v.claim==r.claim && v.position==p;
        });
        if(reservation==m_promotions.end() || !m_world_generator ||
           !m_gpu_promotion_cancel_inbox.active(r.ticket) ||
           !gpu_chunk_claim_current(p,r.claim) || !m_gpu_chunk_claims.at(p).bound ||
           m_world_generator->get_dimension_id()!=static_cast<Dimension_Id>(r.dimension))return Outcome::Rejected;
        const auto zone=Gpu_World_Streaming::zone(gpu_world_window_owner(),p.x,p.y,p.z);
        if(zone!=Gpu_World_Streaming::Zone::Cpu && zone!=Gpu_World_Streaming::Zone::Guard)return Outcome::Rejected;
        try {
            if(!promotion_eligible(p,r.claim))return Outcome::Rejected;
            // The material snapshot carries no authoritative light.
            // Transfer only immutable voxel data and rebuild CPU lighting here.
            constexpr uint32_t dark=0;
            auto prepared=Chunk::from_resident_words(p.x,p.y,p.z,static_cast<Dimension_Id>(r.dimension),
                *m_world_generator,r.blocks,r.meta,std::span<const uint32_t>(&dark,1));
            if(!prepared)return Outcome::Rejected;
            Light_System::init_chunk_sky_light(*prepared,*m_world_generator,false);
            if(!commit_gpu_chunk_promotion(r.ticket,std::move(prepared),[]{return true;}))return Outcome::Rejected;
            return m_gpu_arrival_ticket==r.ticket?Outcome::Accepted:Outcome::Committed;
        }catch(...){
            // Only pre-publication preparation/insertion may fail here. The
            // registration journal absorbs and retries secondary failures.
            return Outcome::Rejected;
        }
    },closing);
}
bool Chunk_Manager::commit_gpu_chunk_promotion(uint64_t ticket,std::unique_ptr<Chunk> prepared,
                                               const std::function<bool()>& source_current) {
    if (!ticket || !prepared || !source_current || m_gpu_promotion_cancel_inbox.canceled(ticket)) return false;
    auto reservation=std::find_if(m_promotions.begin(),m_promotions.end(),[&](const auto& p){return p.ticket==ticket;});
    if (reservation==m_promotions.end()) return false;
    const auto p=reservation->position;
    if ((reservation->claim && !gpu_chunk_claim_current(p,reservation->claim)) ||
        !promotion_eligible(p,reservation->claim) || prepared->m_world_generator!=m_world_generator ||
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
    pooled->m_column_top_opaque=std::move(prepared->m_column_top_opaque);
    pooled->mark_modified();
    pooled->mark_mesh_dirty();
    // Caller holds GPU-only authority and excludes concurrent producers. This
    // last gate is not itself a cross-thread ownership lock.
    if (!source_current()) return false;
    // Air-only chunks may be omitted by the CPU render feed.
    const auto cpuInstance=pooled->has_blocks()?pooled->get_instance_id():0;
    Chunk_Result result{p,m_generation_id,std::move(pooled)};
    if (!register_arrived_chunk(result)) return false;
    if(cpuInstance)m_gpu_promotion_commit_inbox.set_applying_instance(ticket,cpuInstance);
    // Authority is irreversible after insertion, but the GPU source must
    // remain frozen until all secondary stages and public residency succeed.
    if (m_chunk_arrival.pending()) {
        assert(!m_gpu_arrival_ticket && m_chunk_arrival.contains(p));
        m_gpu_arrival_ticket=ticket;
    }
    m_gpu_promotion_cancel_inbox.forget(ticket);
    *reservation={};
    return true;
}

void Chunk_Manager::collect_finished_chunks() {
    OC_ZONE("ChunkMgr::collect_finished_chunks");
    // One small GPU submission OR one nonblocking completion per frame.
    if (m_legacy_gpu_service.is_owner()) pump_gpu_worldgen();
    else return_stalled_gpu_pending_to_cpu();

    using Budget=Chunk_Residency::ArrivalBudget;
    const bool capturing=capture_active();
    const size_t chunk_hard_cap=capturing ? capture_max_finished_chunks_per_frame : Budget::limit;
    const auto chunk_apply_start = std::chrono::steady_clock::now();
    size_t processed_chunks = 0;
    resume_chunk_arrival();
    while (!m_chunk_arrival.pending() && processed_chunks < chunk_hard_cap) {
        if (!capturing && !Budget::allow(processed_chunks,
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - chunk_apply_start).count())) break;
        Chunk_Result result;
        if (m_chunk_arrival_waiting.chunk) result=std::move(m_chunk_arrival_waiting);
        else if (!m_completed_jobs.try_pop(result)) break;
        ++processed_chunks;

        const auto ticket=result.lease.ticket();
        const auto p=result.position;
        // Reservation is retained by the result until its destructor, even if
        // an earlier cancellation removed its coordinate marker.
        if(result.generation_id!=m_generation_id||!m_requested_chunks.matches(p.x,p.y,p.z,ticket))continue;
        if(cpu_generation_excluded(p)){
            m_requested_chunks.erase(p.x,p.y,p.z,ticket);
            continue;
        }
        if (!result.chunk) {
            m_requested_chunks.erase(p.x,p.y,p.z,ticket);
            if (is_chunk_wanted(result.position)) { m_column_backlog_generation=0; m_load_backlog=true; }
            continue;
        }
        if (is_chunk_loaded(result.position.x, result.position.y, result.position.z) ||
            !is_chunk_wanted(result.position)) {
            m_requested_chunks.erase(p.x,p.y,p.z,ticket);
            continue;
        }
        // CPU work already running when the ordinary slider shrank must not
        // resurrect unsaved procedural chunks in the GPU-only visual ring.
        if(m_vulkan_primary && m_gpu_generation_producer &&
           gpu_generation_candidate(result.position) && !result.chunk->is_modified()){
            const auto region=m_gpu_persistence_region?m_gpu_persistence_region:m_world_file.open_region(m_generation_folder);
            const bool saved=region && m_chunk_io->try_has_saved(region,Region_File::Key{
                result.position.x,result.position.y,result.position.z});
            if(!saved){m_requested_chunks.erase(p.x,p.y,p.z,ticket);m_column_backlog_generation=0;m_load_backlog=true;continue;}
        }
        if(result.visual_image&&exact_visual_far(p)&&!result.chunk->is_modified()&&
           m_surface_verified_columns.contains(p.x,0,p.z)&&
           m_exact_visual.insert(std::move(result.visual_image))){
            ++m_chunk_set_epoch;
            m_requested_chunks.erase(p.x,p.y,p.z,ticket);
            if(Mesh_Trace::on())Mesh_Trace::point("org_exact_visual_ready",p,m_exact_visual.size(),m_exact_visual.bytes());
            continue; // private Chunk is released; only immutable render source remains
        }
        try {
            if (!register_arrived_chunk(result)) {m_column_backlog_generation=0;m_load_backlog=true;}
            m_requested_chunks.erase(p.x,p.y,p.z,ticket);
        } catch (const std::bad_alloc&) {
            // Table growth failed before publication. Retain the exact result and
            // requested marker; even capture mode can retry without regeneration.
            m_chunk_arrival_waiting=std::move(result);
            break;
        }
    }

    if (m_chunk_arrival.pending()) return; // do not advance invalidated light scratch before retry

    m_light_system.advance(chunk_apply_start);
    m_light_system.advance_light_checkpoints(chunk_apply_start);

}

void Chunk_Manager::collect_finished_mesh_jobs() {
    OC_ZONE("ChunkMgr::collect_finished_mesh_jobs");

    const size_t mesh_cap = capture_active() ? capture_max_finished_meshes_per_frame : 32;
    size_t processed_meshes = 0;
    size_t processed_urgent = 0;
    // Applying a completed mesh only moves its packed GPU payload and section metadata.
    // Drain bursts instead of leaving finished work queued behind a four-result limit.
    constexpr double apply_budget_ms = 1.5;
    const auto apply_start = std::chrono::steady_clock::now();
    const size_t mesh_hard_cap = capture_active() ? mesh_cap : 192;
    while (true) {
        Mesh_Result result;
        // Bound the urgent lane too: continuous edits and failure notices must
        // not starve the ordinary completion lane or monopolize the owner.
        const bool is_urgent = processed_urgent < Mesh_Work_Budget::urgent_drain_limit &&
            m_completed_urgent_mesh_jobs.try_pop(result);
        if (is_urgent) ++processed_urgent;
        else {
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
        // Even stale instance/sequence and failure results retire exactly one
        // accepted job. Old world results must not debit the new generation.
        m_mesh_work_budget.completed(result.urgent);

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

        if (result.failed) {
            chunk->mark_mesh_dirty();
            continue;
        }

        // Пометка грязности пришла после снимка этой задачи (например, свет соседа пересчитали уже
        // после постановки): снимок её не учитывает. apply_mesh снимает флаг, поэтому без сравнения
        // счётчика такая правка терялась бы, и меш оставался устаревшим.
        const bool dirtied_after_snapshot = chunk->get_dirty_epoch() != result.dirty_epoch;
        // Флаг геометрии до применения: применение его сбрасывает, а повторная пометка должна остаться
        // световой, если после снимка менялся только свет.
        const bool geometry_dirty_before_apply = chunk->is_geometry_dirty();
        result.meshes.urgent_update = result.urgent;
        if (!chunk->apply_mesh(std::move(result.meshes))) continue;
        Mesh_Trace::point("gl_mesh_apply",result.position,result.seq,chunk->get_meshes().gpu_words.size());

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
    if (!m_mesh_work_budget.can_admit(false)) return;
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
        if (!m_chunk_arrival.visible(key)) return;
        if (!chunk->is_mesh_dirty()) return;
        if (m_pending_mesh_rebuilds.contains(key.x, key.y, key.z)) return;
        ++dirty_seen;
        const bool first_mesh = chunk->get_mesh_version() == 0;
        if (!first_mesh && !capture_active() && m_light_system.pending_sky_columns()!=0 &&
            m_light_system.has_pending_sky_column(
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
    drain_gpu_claim_publications(true);
    drain_deferred_gpu_claim_cancels(true);
    cancel_all_gpu_promotions();
    drain_retired_gpu_chunk_releases(true);
    // Prevent old workers from publishing results while clear() is releasing
    // their chunk slots. Do not restart this manager; Game replaces it.
    stop_workers();
}

void Chunk_Manager::clear() {
    m_far_saved_lane.reset(); // invalidate old saved draw token before rebinding/clearing storage
    clear_work_receipts();
    clear_deferred_interior();clear_exact_visual();clear_surface_previews();m_surface_verified_columns.clear();m_surface_refined_columns.clear();m_far_fluid_visual_holds={};
    drain_gpu_claim_publications(true);
    drain_deferred_gpu_claim_cancels(true);
    cancel_all_gpu_promotions();
    drain_retired_gpu_chunk_releases(true);
    m_promotion_tracking_safe=false;
    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        // Invalidate foreign GPU readers BEFORE changing the owner generation.
        m_gpu_claim_read_view->begin_generation(m_generation_id+1);
        ++m_generation_id;
    }
    clear_gpu_worldgen();
    // Game calls clear only after a successful save_world and worker quiescence.
    m_chunks.for_each([this](const glm::ivec3& position, const Chunk_Ptr&) {
        m_unloaded_since_last_query.push_back(position);
    });
    m_processing_entities.deactivate_all();
    m_chunk_arrival.clear();
    m_arrival_liquid_masks.reset();
    m_arrival_source_masks.reset();
    m_arrival_lease={};
    m_arrival_timing={};
    m_deadline_latency.clear();
    m_pair_edit.reset();
    if (m_gpu_arrival_ticket) {
        m_gpu_promotion_commit_inbox.discard_accepted(m_gpu_arrival_ticket);
        m_gpu_arrival_ticket=0;
    }
    m_chunk_arrival_deferred = false;
    m_chunk_arrival_waiting={};
    m_chunks.clear();
    Mesh_Trace::event("org_reset");
    m_retirement_scan.reset();
    m_has_last_pos=false;
    m_player_velocity=glm::vec3(0.0f);
    m_stream_forecast={};
    m_unload_backlog=false;
    m_gpu_cpu_handoff_dirty=false;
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
    m_light_system.clear();
    m_cold_melt_cursor=0;m_cold_melt_elapsed=0.f;
    m_fluids.clear();
    m_processing_fluid_ticks = false;
    m_fluid_save_pending.clear();
    m_fluid_save_queue.clear();
    m_player_chunk = {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
    m_player_chunk_y = 0;
    m_gpu_world_window_view.publish(gpu_world_window_owner());

    {
        std::lock_guard<std::mutex> lock(m_job_mutex);
        m_pending_jobs.clear();
        m_pending_region_prep_jobs.clear();
        m_pending_job_count.store(0);
        m_pending_mesh_jobs.clear();
        m_pending_mesh_count.store(0);
        m_pending_disk_reads.clear();
        m_region_waiting_columns.clear();
        m_regions_preparing.clear();
        m_region_prep_queued_mask.clear();
        // Completion producers use the same lock for admission. The priority
        // queue's clear() requires producers to be excluded (including flag publication).
        m_completed_jobs.clear();
        m_completed_mesh_jobs.clear();
        m_completed_urgent_mesh_jobs.clear();
        m_mesh_work_budget.reset();
    }
    m_urgent_mesh_set.clear();
    m_urgent_mesh_list.clear();
}

Chunk* Chunk_Manager::get_chunk(int cx, int cy, int cz) {
    return chunk_visible(cx,cy,cz) ? m_chunks.find(cx, cy, cz) : nullptr;
}

const Chunk* Chunk_Manager::get_chunk(int cx, int cy, int cz) const {
    return chunk_visible(cx,cy,cz) ? m_chunks.find(cx, cy, cz) : nullptr;
}

const Chunk* Chunk_Manager::cached_voxel_read_chunk(int cx,int cy,int cz) const {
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
    return chunk;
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

    const auto* chunk=cached_voxel_read_chunk(cx,cy,cz);
    if (chunk) {
        return chunk->get_block(lx, ly, lz);
    }

    if (m_world_generator) {
        return m_world_generator->get_block(wx, wy, wz);
    }

    return Block_Types::Air;
}

Block_Types Chunk_Manager::get_loaded_block_world(int wx,int wy,int wz) const {
    if(wy<Config::world_min_y||wy>Config::world_max_y)return Block_Types::Air;
    const int cx=Math_Helpers::floor_div(wx,Config::chunk_size);
    const int cy=Math_Helpers::floor_div(wy,Config::chunk_height);
    const int cz=Math_Helpers::floor_div(wz,Config::chunk_size);
    const auto* chunk=cached_voxel_read_chunk(cx,cy,cz);
    if(!chunk)return Block_Types::Air;
    return chunk->get_block(wx-cx*Config::chunk_size,wy-cy*Config::chunk_height,wz-cz*Config::chunk_size);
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
    if (pair_edit_contains({wx,wy,wz})) return false;
    if (wy < Config::world_min_y || wy > Config::world_max_y) return false;
    const int cx = Math_Helpers::floor_div(wx, Config::chunk_size);
    const int cy = Math_Helpers::floor_div(wy, Config::chunk_height);
    const int cz = Math_Helpers::floor_div(wz, Config::chunk_size);
    Chunk* chunk = get_chunk(cx, cy, cz);
    if (!chunk) return false;
    const int lx = wx - cx * Config::chunk_size;
    const int ly = wy - cy * Config::chunk_height;
    const int lz = wz - cz * Config::chunk_size;
    const auto old_meta=chunk->get_meta(lx,ly,lz);
    if(old_meta==meta)return false;
    const auto old_type=chunk->get_block(lx,ly,lz);
    chunk->set_meta(lx, ly, lz, meta);
    drop_surface_preview(cx,cz);
    // Метаданные блока (направление, состояние печи и т.п.) сохраняются тем же путём,
    // что и id блока. Запись асинхронная, поэтому кадр не ждёт завершения дискового IO.
    if (!save_chunk_to_disk(*chunk)) {
        if (!m_fluid_save_pending.contains(cx, cy, cz)) {
            m_fluid_save_pending.insert(cx, cy, cz);
            m_fluid_save_queue.push_back({cx, cy, cz});
        }
    }
    // Метаданные влияют только на грани самого блока (соседние чанки не пересобираем).
    request_urgent_mesh_rebuild(cx, cy, cz);
    if(m_block_change_listener)m_block_change_listener({wx,wy,wz},Old_Block{old_type,old_meta});
    return true;
}

// Центральная точка изменения блока в мировых координатах. Помимо самих данных здесь
// синхронизируются block entities, свет, меши соседей и флаг сохранения чанка.
bool Chunk_Manager::freeze_surface_source(glm::ivec3 p) {
    if(p.y<=Config::world_min_y||p.y>=Config::world_max_y)return false;
    // Only touch an already resident, clear raw water source. Do not generate a
    // chunk to decide, overwrite metadata, or roof over an aquatic plant.
    auto sample=[&](glm::ivec3 q)->std::optional<Block_Types>{
        const auto c=get_chunk_coords_for_world(q.x,q.y,q.z);const auto* ch=get_chunk(c.x,c.y,c.z);
        if(!ch)return {};
        const auto l=q-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
        return ch->get_block(l.x,l.y,l.z);
    };
    const auto here=sample(p);
    if(here!=Block_Types::Water||get_block_meta_world(p.x,p.y,p.z)!=0)return false;
    const auto above=sample(p+glm::ivec3(0,1,0)),below=sample(p-glm::ivec3(0,1,0));
    if(!above||!below||!Frost_Step::eligible(*here,0,*above,*below))return false;
    try{
        return set_block_world(p.x,p.y,p.z,Block_Types::Frost_Sheet,Frost_Step::marker);
    }catch(const std::bad_alloc&){return false;}
}

bool Chunk_Manager::set_block_world(int wx, int wy, int wz, Block_Types type, uint8_t meta) {
    if (pair_edit_contains({wx,wy,wz})) return false;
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

    // Even diagnostic/Creative placement must not make the transient block
    // permanent. Queue the thaw before the primary write. Older persisted
    // frost cells are re-admitted from their nonzero sparse marker.
    if(type==Block_Types::Frost_Sheet) {
        meta=Frost_Step::marker;
        m_fluids.schedule_frost({wx,wy,wz},Frost_Step::thaw_ticks(wx,wz));
    }

    const Block_Types old_type = chunk->get_block(lx, ly, lz);
    // Repeated placement must not change already paid settings. Only the
    // beacon panel's metadata transaction sets an effect on its owner.
    if(type==Beacon_Logic::block&&old_type==type)meta=chunk->get_meta(lx,ly,lz);
    if (block_entity_type_for(old_type)!=block_entity_type_for(type) ||
        (old_type!=type&&Anvil_Wear::is_anvil(old_type)&&Anvil_Wear::is_anvil(type)))
        return set_entity_block_world({wx,wy,wz},*chunk,{lx,ly,lz},old_type,type,meta);
    const Block_Registry& registry = Block_Registry::get_instance();
    const bool* sky_transparent = registry.sky_transparent_table();
    const bool sky_opacity_changed = sky_transparent[static_cast<Block_ID>(old_type)] !=
                                     sky_transparent[static_cast<Block_ID>(type)];
    // Зафиксировать старый top ДО изменения блока: от него зависит диапазон, который
    // придётся перелить после правки. Кэш остаётся прежним до обработки отложенной задачи.
    if (sky_opacity_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
        (void)m_light_system.sunlight_height_at(wx, wz);
    // Reserve metadata before changing the ID, so a failed allocation cannot
    // leave a newly placed block with its orientation/half bit missing.
    const auto old_meta=chunk->get_meta(lx,ly,lz);
    if (old_type == type && old_meta == meta) return false;
    chunk->prepare_meta_write(lx,ly,lz,meta);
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
    if (shared_chest_block(type) && meta_changed) refresh_chest_visual_neighbors({wx,wy,wz});
    // Entity-type transitions were handled by set_entity_block_world above.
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
    // (см. Light_System source index). Правка пересчитывает свет только в кубе вокруг себя: свет блока не
    // уходит дальше Config::max_light_level клеток.
    const glm::ivec3 world_pos{wx, wy, wz};

    if (old_type != type) {
        m_light_system.remove_light_source(world_pos,old_type);
        m_light_system.add_light_source(world_pos,type);
    }

    m_light_system.block_changed(world_pos,old_type,type,m_processing_fluid_ticks||m_processing_granular_ticks);

    // Прямой солнечный свет пересчитывается от карты высот, а не синхронно в обработчике
    // правки. Колонка попадёт в frame-budget очередь; меши этой колонки не отправятся на
    // перестройку, пока новая карта света не будет применена.
    if (sky_opacity_changed) m_light_system.queue_sunlight_edit(wx, wy, wz);

    // Отмечаем чанк изменённым и сразу ставим актуальный снимок в асинхронную очередь.
    // Главный поток копирует данные в stage, но сам файл пишет отдельный writer-поток.
    // Chunk_IO объединяет ещё не начатые записи одного ключа, чтобы серия быстрых правок
    // не создавала очередь из устаревших копий одного и того же чанка.
    chunk->mark_modified();
    if (m_processing_fluid_ticks||m_processing_granular_ticks) {
        if (!m_fluid_save_pending.contains(cx, cy, cz)) {
            m_fluid_save_pending.insert(cx, cy, cz);
            m_fluid_save_queue.push_back({cx, cy, cz});
        }
    } else if (!save_chunk_to_disk(*chunk)) {
        if (!m_fluid_save_pending.contains(cx, cy, cz)) {
            m_fluid_save_pending.insert(cx, cy, cz);
            m_fluid_save_queue.push_back({cx, cy, cz});
        }
    }

    // Соседние жидкости должны отреагировать на правку (вода хлынет в пробитую стену).
    m_fluids.notify_changed(*this, world_pos);
    if(old_type!=type||meta_changed)drop_surface_preview(cx,cz);
    if(m_block_change_listener&&(old_type!=type||meta_changed))m_block_change_listener(world_pos,Old_Block{old_type,old_meta});

    return true;
}

// Stateful single-cell edits use the existing recovery journal. Ordinary
// blocks and fluid ticks retain the original fast path.
bool Chunk_Manager::set_entity_block_world(glm::ivec3 pos, Chunk& chunk, glm::ivec3 local,
                                           Block_Types old_type, Block_Types type, uint8_t meta,
                                           std::vector<Item_Stack>* coffer_slots) {
    if (!resume_pair_edit()) return false;
    // A listener can run while a previous journal is drained. Revalidate
    // the target before preparing resources for the new edit.
    const auto c=get_chunk_coords_for_world(pos.x,pos.y,pos.z);
    if (get_chunk(c.x,c.y,c.z)!=&chunk || chunk.get_block(local.x,local.y,local.z)!=old_type) return false;
    const auto old_entity=block_entity_type_for(old_type), new_entity=block_entity_type_for(type);
    // Fresh blocks from player placement and commands are unconfigured.
    // Existing saved blocks keep their explicit legacy effect metadata.
    if(new_entity==Block_Entity_Type::Expedition_Beacon)meta=Beacon_Logic::unconfigured;
    if(coffer_slots&&(new_entity!=Block_Entity_Type::Rift_Coffer||coffer_slots->size()!=Block_Entity_Slots::chest))return false;
    const bool same_anvil=old_type!=type&&Anvil_Wear::is_anvil(old_type)&&Anvil_Wear::is_anvil(type);
    if (!same_anvil && (old_entity==new_entity || (old_entity!=Block_Entity_Type::None && new_entity!=Block_Entity_Type::None)))
        return false;
    Pair_Edit_Journal journal{};
    journal.count=1;
    auto& e=journal.cells[0];
    e.pos=pos; e.chunk=c; e.local=local; e.old_type=old_type; e.new_type=type; e.changed=true;
    try {
        const auto& registry=Block_Registry::get_instance();
        const auto* sky=registry.sky_transparent_table();
        const auto* transparency=registry.sky_transparent_table();
        e.sky_changed=sky[static_cast<Block_ID>(old_type)]!=sky[static_cast<Block_ID>(type)];
        e.light_changed=transparency[static_cast<Block_ID>(old_type)]!=transparency[static_cast<Block_ID>(type)] ||
            get_block_props(old_type).light_emission!=get_block_props(type).light_emission;
        if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
            (void)m_light_system.sunlight_height_at(pos.x,pos.z);
        chunk.prepare_pair_write(type,size_t(meta!=0));
        if (new_entity!=Block_Entity_Type::None && !same_anvil) {
            // All entity/index allocations precede the grid commit. No observer
            // or callback runs between this admission and the prepared write.
            if (!Block_Entity_Admission::insert(m_block_entities,m_processing_entities,m_hoppers,
                    m_hoppers_resident,pos,c,new_entity,true)) return false;
            if(coffer_slots) m_block_entities.find(pos)->second.slots.swap(*coffer_slots);
        }
    } catch (const std::bad_alloc&) { return false; }
    m_pair_edit=std::move(journal);
    chunk.set_block(local.x,local.y,local.z,type);
    chunk.set_meta(local.x,local.y,local.z,meta);
    if (old_entity!=Block_Entity_Type::None && !same_anvil) // allocation-free removal
        sync_block_entity(pos.x,pos.y,pos.z,old_type,type);
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::move_gravity_anvil_world(glm::ivec3 from,glm::ivec3 to,
        Block_Types anvil,uint8_t anvil_meta,Block_Types displaced,uint8_t displaced_meta) {
    using B=Block_Types;
    using E=Block_Entity_Type;
    if(!Anvil_Wear::is_anvil(anvil)||(displaced!=B::Air&&displaced!=B::Water)||
       from.y<=Config::world_min_y||from.y>Config::world_max_y||
       to!=from-glm::ivec3(0,1,0)||!resume_pair_edit())return false;
    Pair_Edit_Journal journal{};
    journal.count=2;
    std::array<Chunk*,2> chunks{};
    const auto* sky=Block_Registry::get_instance().sky_transparent_table();
    const std::array<glm::ivec3,2> positions{from,to};
    const std::array<B,2> old_types{anvil,displaced},new_types{displaced,anvil};
    const std::array<uint8_t,2> old_meta{anvil_meta,displaced_meta},new_meta{displaced_meta,anvil_meta};
    // Generated stations can be lazy (no owner yet), but a resident existing
    // station must never lose its two input slots on a gravity edit.
    if(m_block_entities.contains(to))return false;
    if(const auto it=m_block_entities.find(from);it!=m_block_entities.end()&&
       (it->second.type!=E::Anvil||it->second.has_pair()||
        it->second.slots.size()!=Block_Entity_Slots::enchanting_table))return false;
    try {
        for(size_t i=0;i<2;++i){
            auto& e=journal.cells[i];e.pos=positions[i];
            e.chunk=get_chunk_coords_for_world(e.pos.x,e.pos.y,e.pos.z);
            if(m_chunk_arrival.pending()&&m_chunk_arrival.contains(e.chunk))return false;
            e.local=e.pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            chunks[i]=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
            if(!chunks[i]||chunks[i]->get_block(e.local.x,e.local.y,e.local.z)!=old_types[i]||
               chunks[i]->get_meta(e.local.x,e.local.y,e.local.z)!=old_meta[i])return false;
            e.old_type=old_types[i];e.new_type=new_types[i];e.target_meta=new_meta[i];e.changed=true;
            e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(e.new_type)];
            e.light_changed=e.sky_changed||get_block_props(e.old_type).light_emission!=get_block_props(e.new_type).light_emission;
            if(e.sky_changed&&(!m_world_generator||m_world_generator->get_dimension().has_sky_light))
                (void)m_light_system.sunlight_height_at(e.pos.x,e.pos.z);
        }
        for(size_t i=0;i<2;++i){
            size_t meta_pairs=0;
            for(size_t k=0;k<2;++k)if(chunks[k]==chunks[i]&&new_meta[k])++meta_pairs;
            chunks[i]->prepare_pair_write(new_types[i],meta_pairs,false);
        }
        // Admission allocates before changing either cell. An anvil is not
        // indexed as a processing entity; only the two station slots are state.
        if(!Block_Entity_Admission::insert(m_block_entities,m_processing_entities,m_hoppers,
              m_hoppers_resident,to,journal.cells[1].chunk,E::Anvil,true))return false;
        if(auto source=m_block_entities.find(from);source!=m_block_entities.end())
            m_block_entities.find(to)->second.slots.swap(source->second.slots);
    }catch(const std::bad_alloc&){return false;}
    m_pair_edit=std::move(journal);
    for(size_t i=0;i<2;++i){
        const auto& e=m_pair_edit->cells[i];
        chunks[i]->set_block(e.local.x,e.local.y,e.local.z,e.new_type);
        chunks[i]->set_meta(e.local.x,e.local.y,e.local.z,e.target_meta);
    }
    sync_block_entity(from.x,from.y,from.z,anvil,displaced);
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::advance_anvil_wear_world(glm::ivec3 p,const Block_Entity* expected,
        Block_Types observed,const Anvil_Spill_Reserve& reserve) {
    if (!expected || !Anvil_Wear::is_anvil(observed) ||
        p.y<Config::world_min_y || p.y>Config::world_max_y || !resume_pair_edit()) return false;
    const auto c=get_chunk_coords_for_world(p.x,p.y,p.z);
    auto still_here=[&]{
        return is_chunk_loaded(c.x,c.y,c.z) && get_block_world(p.x,p.y,p.z)==observed &&
               std::as_const(*this).get_block_entity(p.x,p.y,p.z)==expected &&
               expected->type==Block_Entity_Type::Anvil &&
               expected->slots.size()==Block_Entity_Slots::enchanting_table;
    };
    if(!still_here())return false;
    const auto next=Anvil_Wear::advanced(observed);
    const auto l=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    std::function<void()> publish;
    if(next==Block_Types::Air&&std::ranges::any_of(expected->slots,
        [](const Item_Stack& item){return !item.is_empty();})){
        // Generic set_block_world removes the old entity; the remaining
        // slots must have a guaranteed destination before reaching that point.
        try{
            if(!reserve || !reserve(expected->slots,publish) || !publish || !still_here())return false;
        }catch(const std::bad_alloc&){return false;}
    }
    auto* chunk=get_chunk(c.x,c.y,c.z);
    if(!chunk || !set_entity_block_world(p,*chunk,l,observed,next,
        next==Block_Types::Air?0:chunk->get_meta(l.x,l.y,l.z)))return false;
    if(publish)publish();
    return true;
}

// Single-cell farming changes need the same commit/recovery contract as
// structures, without allocating a dynamic plan or copying a whole chunk.
bool Chunk_Manager::set_plant_block_world(glm::ivec3 pos, Block_Types type, uint8_t meta) {
    if (pos.y<Config::world_min_y || pos.y>Config::world_max_y || !resume_pair_edit()) return false;
    Pair_Edit_Journal journal{};
    journal.count=1;
    auto& e=journal.cells[0];
    e.pos=pos;
    e.chunk=get_chunk_coords_for_world(pos.x,pos.y,pos.z);
    e.local=pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    auto* chunk=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
    if (!chunk) return false;
    const auto& l=e.local;
    e.old_type=chunk->get_block(l.x,l.y,l.z);
    e.new_type=type;
    if (block_entity_type_for(e.old_type)!=Block_Entity_Type::None ||
        block_entity_type_for(type)!=Block_Entity_Type::None || m_block_entities.contains(pos)) return false;
    e.changed=e.old_type!=type || chunk->get_meta(l.x,l.y,l.z)!=meta;
    if (!e.changed) return true;
    try {
        const auto& registry=Block_Registry::get_instance();
        const auto* sky=registry.sky_transparent_table();
        const auto* transparent=registry.sky_transparent_table();
        e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(type)];
        e.light_changed=transparent[static_cast<Block_ID>(e.old_type)]!=transparent[static_cast<Block_ID>(type)] ||
            get_block_props(e.old_type).light_emission!=get_block_props(type).light_emission;
        if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
            (void)m_light_system.sunlight_height_at(pos.x,pos.z);
        if (e.old_type!=type) chunk->prepare_pair_write(type,size_t(meta!=0));
        else chunk->prepare_meta_write(l.x,l.y,l.z,meta);
    } catch (const std::bad_alloc&) { return false; }
    m_pair_edit=std::move(journal);
    chunk->set_block(l.x,l.y,l.z,type);
    chunk->set_meta(l.x,l.y,l.z,meta);
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::place_player_block_world(glm::ivec3 pos, Block_Types type, uint8_t meta) {
    if(Leaf_Decay::leaf(type))meta|=Leaf_Decay::persistent_bit;
    if (type==Block_Types::Air || pos.y<Config::world_min_y || pos.y>Config::world_max_y ||
        !resume_pair_edit()) return false;
    const auto c=get_chunk_coords_for_world(pos.x,pos.y,pos.z);
    auto* chunk=get_chunk(c.x,c.y,c.z);
    if (!chunk) return false;
    const auto l=pos-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    const auto old=chunk->get_block(l.x,l.y,l.z);
    if(Double_Flower::part(old)||Double_Flower::upper(type))return false;
    if(Double_Flower::lower(type)){
        if(old!=Block_Types::Air||pos.y<=Config::world_min_y||pos.y>=Config::world_max_y)return false;
        const auto above=pos+glm::ivec3(0,1,0),below=pos-glm::ivec3(0,1,0);
        const auto ac=get_chunk_coords_for_world(above.x,above.y,above.z),bc=get_chunk_coords_for_world(below.x,below.y,below.z);
        if(!is_chunk_loaded(ac.x,ac.y,ac.z)||!is_chunk_loaded(bc.x,bc.y,bc.z)||
           get_block_world(above.x,above.y,above.z)!=Block_Types::Air||
           !Double_Flower::soil_for(type,get_block_world(below.x,below.y,below.z)))return false;
        std::vector<glm::ivec3> changed;
        return set_structure_blocks_world({{pos,type},{above,Double_Flower::other(type)}},changed);
    }
    if(Ladder_Mount::ladder(type)){
        if(old!=Block_Types::Air||
           Ladder_Mount::state(pos,meta,[&](glm::ivec3 q)->std::optional<Block_Types>{
               const auto sc=get_chunk_coords_for_world(q.x,q.y,q.z);
               if(!is_chunk_loaded(sc.x,sc.y,sc.z))return {};
               return get_block_world(q.x,q.y,q.z);
           },type)!=Ladder_Mount::State::Supported)return false;
    }
    if(Plant_Harvest::floor_plant(type)){
        if(old!=Block_Types::Air||pos.y<=Config::world_min_y)return false;
        const auto below=pos-glm::ivec3(0,1,0);
        const auto bc=get_chunk_coords_for_world(below.x,below.y,below.z);
        if(!is_chunk_loaded(bc.x,bc.y,bc.z)||!Plant_Harvest::soil(type,get_block_world(below.x,below.y,below.z)))return false;
    }
    if(type==Lily_Pad::block){
        if(pos.y>=Config::world_max_y)return false;
        const auto above=pos+glm::ivec3(0,1,0);
        const auto ac=get_chunk_coords_for_world(above.x,above.y,above.z);
        if(!is_chunk_loaded(ac.x,ac.y,ac.z)||
           !Lily_Pad::may_place(old,chunk->get_meta(l.x,l.y,l.z),get_block_world(above.x,above.y,above.z)))return false;
    }
    if(Waterlogged::aquatic(type)){
        if(old!=Block_Types::Water)return false; // no free water created by placing an item on land
        meta=Waterlogged::level(chunk->get_meta(l.x,l.y,l.z));
    }
    if (old==type || block_entity_type_for(old)!=Block_Entity_Type::None ||
        m_block_entities.contains(pos)) return false;
    if (block_entity_type_for(type)!=Block_Entity_Type::None)
        return set_entity_block_world(pos,*chunk,l,old,type,meta);
    return set_plant_block_world(pos,type,meta);
}

bool Chunk_Manager::place_coffer_world(glm::ivec3 pos,const Item_Stack& item) {
    if(pos.y<Config::world_min_y||pos.y>Config::world_max_y||!resume_pair_edit())return false;
    const auto c=get_chunk_coords_for_world(pos.x,pos.y,pos.z);auto* chunk=get_chunk(c.x,c.y,c.z);
    if(!chunk||m_block_entities.contains(pos))return false;
    const auto local=pos-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    const auto old=chunk->get_block(local.x,local.y,local.z);
    if(block_entity_type_for(old)!=Block_Entity_Type::None)return false;
    try {
        std::vector<Item_Stack> slots(Coffer_Payload::slots);
        if(!Coffer_Payload::unpack(item,slots))return false;
        return set_entity_block_world(pos,*chunk,local,old,Block_Types::Rift_Coffer,0,&slots);
    }catch(const std::bad_alloc&){return false;}
}

bool Chunk_Manager::pair_edit_contains(glm::ivec3 pos) const noexcept {
    if (!m_pair_edit) return false;
    for (size_t i=0;i<m_pair_edit->count;++i) if (m_pair_edit->cell(i).pos==pos) return true;
    return false;
}

bool Chunk_Manager::pair_edit_pins(glm::ivec3 chunk) const noexcept {
    if (!m_pair_edit) return false;
    for (size_t i=0;i<m_pair_edit->count;++i) if (m_pair_edit->cell(i).chunk==chunk) return true;
    return false;
}

bool Chunk_Manager::set_block_pair_world(glm::ivec3 a, glm::ivec3 b, Block_Types type,
                                         uint8_t meta_a, uint8_t meta_b) {
    if (a == b || !resume_pair_edit()) return false;
    if (block_entity_type_for(type) != Block_Entity_Type::None) return false;
    Pair_Edit_Journal journal{};
    const std::array<glm::ivec3,2> positions{a,b};
    const std::array<uint8_t,2> metas{meta_a,meta_b};
    std::array<Chunk*,2> chunks{};
    const auto& registry=Block_Registry::get_instance();
    const auto* sky=registry.sky_transparent_table();
    const auto* transparent=registry.sky_transparent_table();
    try {
        for (size_t i=0;i<2;++i) {
            auto& e=journal.cells[i];
            e.pos=positions[i];
            if (e.pos.y<Config::world_min_y || e.pos.y>Config::world_max_y) return false;
            e.chunk=get_chunk_coords_for_world(e.pos.x,e.pos.y,e.pos.z);
            e.local=e.pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            chunks[i]=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
            if (!chunks[i]) return false;
            e.old_type=chunks[i]->get_block(e.local.x,e.local.y,e.local.z);
            e.new_type=type;
            if (block_entity_type_for(e.old_type)!=Block_Entity_Type::None) return false;
            e.changed=e.old_type!=type || chunks[i]->get_meta(e.local.x,e.local.y,e.local.z)!=metas[i];
            e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(type)];
            e.light_changed=transparent[static_cast<Block_ID>(e.old_type)]!=transparent[static_cast<Block_ID>(type)] ||
                get_block_props(e.old_type).light_emission!=get_block_props(type).light_emission;
            if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
                (void)m_light_system.sunlight_height_at(e.pos.x,e.pos.z);
        }
        if (chunks[0]==chunks[1]) chunks[0]->prepare_pair_write(type,size_t(meta_a!=0)+size_t(meta_b!=0));
        else for (size_t i=0;i<2;++i) chunks[i]->prepare_pair_write(type,size_t(metas[i]!=0));
    } catch (const std::bad_alloc&) { return false; }
    // No allocations, callbacks or worker publication between primary writes.
    // All target IDs and metadata capacity were prepared for this exact pair.
    m_pair_edit=journal;
    for (size_t i=0;i<2;++i) {
        const auto& l=journal.cells[i].local;
        if (!journal.cells[i].changed) continue;
        chunks[i]->set_block(l.x,l.y,l.z,type);
        chunks[i]->set_meta(l.x,l.y,l.z,metas[i]);
    }
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::set_piston_blocks_world(
    const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
    const std::vector<uint8_t>& metadata) {
    Pair_Edit_Journal journal{};
    if (writes.empty() || writes.size()!=metadata.size() || writes.size()>journal.cells.size() ||
        !resume_pair_edit()) return false;
    journal.count=writes.size();
    // Copper Logic publishes ordered NC itself, including unchanged moving cells.
    // Do not duplicate those notifications during deferred world effects.
    journal.notify_listener=false;
    std::array<Chunk*,64> chunks{};
    const auto& registry=Block_Registry::get_instance();
    const auto* sky=registry.sky_transparent_table();
    const auto* transparent=registry.sky_transparent_table();
    try {
        for (size_t i=0;i<journal.count;++i) {
            auto& e=journal.cells[i];
            e.pos=writes[i].first; e.new_type=writes[i].second;
            if (e.pos.y<Config::world_min_y || e.pos.y>Config::world_max_y) return false;
            for (size_t k=0;k<i;++k) if (journal.cells[k].pos==e.pos) return false;
            e.chunk=get_chunk_coords_for_world(e.pos.x,e.pos.y,e.pos.z);
            e.local=e.pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            chunks[i]=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
            if (!chunks[i]) return false;
            e.old_type=chunks[i]->get_block(e.local.x,e.local.y,e.local.z);
            if (block_entity_type_for(e.old_type)!=Block_Entity_Type::None ||
                block_entity_type_for(e.new_type)!=Block_Entity_Type::None) return false;
            e.changed=e.old_type!=e.new_type || chunks[i]->get_meta(e.local.x,e.local.y,e.local.z)!=metadata[i];
            e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(e.new_type)];
            e.light_changed=transparent[static_cast<Block_ID>(e.old_type)]!=transparent[static_cast<Block_ID>(e.new_type)] ||
                get_block_props(e.old_type).light_emission!=get_block_props(e.new_type).light_emission;
            if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
                (void)m_light_system.sunlight_height_at(e.pos.x,e.pos.z);
        }
        for (size_t i=0;i<journal.count;++i) {
            if (!journal.cells[i].changed) continue;
            size_t meta_pairs=0;
            for (size_t k=0;k<journal.count;++k)
                if (chunks[k]==chunks[i] && journal.cells[k].changed && metadata[k]) ++meta_pairs;
            // Distinct prepared IDs must survive until commit: never reuse an
            // empty palette entry during this multi-ID preparation pass.
            chunks[i]->prepare_pair_write(journal.cells[i].new_type,meta_pairs,false);
        }
    } catch (const std::bad_alloc&) { return false; }
    m_pair_edit=journal;
    for (size_t i=0;i<journal.count;++i) {
        const auto& e=journal.cells[i];
        if (!e.changed) continue;
        chunks[i]->set_block(e.local.x,e.local.y,e.local.z,e.new_type);
        chunks[i]->set_meta(e.local.x,e.local.y,e.local.z,metadata[i]);
    }
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::set_blast_blocks_world(
    const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
    const std::vector<uint8_t>& metadata) {
    if (writes.size()!=metadata.size() || !resume_pair_edit()) return false;
    if (writes.empty()) return true;
    Pair_Edit_Journal j{};
    j.count=writes.size();
    std::vector<Chunk*> chunks;
    try {
        j.blast_cells.resize(j.count);
        chunks.resize(j.count);
        std::set<std::array<int,3>> seen;
        std::map<Chunk*,size_t> meta_capacity;
        const auto& registry=Block_Registry::get_instance();
        const auto* sky=registry.sky_transparent_table();
        const auto* transparent=registry.sky_transparent_table();
        for (size_t i=0;i<j.count;++i) {
            auto& e=j.blast_cells[i]; e.pos=writes[i].first; e.new_type=writes[i].second;
            if (e.pos.y<Config::world_min_y || e.pos.y>Config::world_max_y ||
                !seen.insert({e.pos.x,e.pos.y,e.pos.z}).second) return false;
            e.chunk=get_chunk_coords_for_world(e.pos.x,e.pos.y,e.pos.z);
            e.local=e.pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            auto* chunk=chunks[i]=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
            if (!chunk) return false;
            e.old_type=chunk->get_block(e.local.x,e.local.y,e.local.z);
            // These transactions never create containers. A sponge absorption
            // can wet the sponge and clear a co-located source atomically.
            if (e.new_type!=Block_Types::Air && e.new_type!=e.old_type &&
                !(e.old_type==Block_Types::Air && e.new_type==Block_Types::Dynamite) &&
                !(e.old_type==Block_Types::Sponge && e.new_type==Block_Types::Wet_Sponge && metadata[i]==0))
                return false;
            e.changed=e.old_type!=e.new_type || chunk->get_meta(e.local.x,e.local.y,e.local.z)!=metadata[i];
            if (!e.changed) continue;
            auto [it,first]=meta_capacity.try_emplace(chunk,0);
            e.save_first=first;
            it->second+=size_t(metadata[i]!=0);
            e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(e.new_type)];
            e.light_changed=transparent[static_cast<Block_ID>(e.old_type)]!=transparent[static_cast<Block_ID>(e.new_type)] ||
                get_block_props(e.old_type).light_emission!=get_block_props(e.new_type).light_emission;
            if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
                (void)m_light_system.sunlight_height_at(e.pos.x,e.pos.z);
        }
        // Prepare Air plus the narrow, non-container replacement cases.
        for (auto [chunk,metas]:meta_capacity) chunk->prepare_pair_write(Block_Types::Air,metas,false);
        for(size_t i=0;i<j.count;++i){
            const auto& cell=j.blast_cells[i];
            if(cell.changed&&(cell.new_type==Block_Types::Dynamite||cell.new_type==Block_Types::Wet_Sponge))
                chunks[i]->prepare_pair_write(cell.new_type,0,false);
        }
    } catch (const std::bad_alloc&) { return false; }
    m_pair_edit=std::move(j);
    for (size_t i=0;i<writes.size();++i) {
        const auto& e=m_pair_edit->cell(i);
        if (!e.changed) continue;
        chunks[i]->set_block(e.local.x,e.local.y,e.local.z,e.new_type);
        chunks[i]->set_meta(e.local.x,e.local.y,e.local.z,metadata[i]);
    }
    // Removal only: erase container/index entries and unlink double chests;
    // no creation or allocation. Loot has already been staged by the caller.
    for (const auto& e:m_pair_edit->blast_cells)
        if (e.changed && e.old_type!=e.new_type)
            sync_block_entity(e.pos.x,e.pos.y,e.pos.z,e.old_type,e.new_type);
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::set_structure_blocks_world(
    const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
    std::vector<glm::ivec3>& out_changed, Block_Entity_Map* prepared_chests,
    const std::vector<uint8_t>* metadata) {
    if ((metadata&&metadata->size()!=writes.size())||!resume_pair_edit()) return false;
    if (writes.empty()) return !prepared_chests || prepared_chests->empty();
    // Keep first occurrence order, but last value wins. Tree plans can clear
    // a sapling and then place a trunk in the same cell, or overlap leaves.
    Pair_Edit_Journal j{};
    std::vector<Chunk*> chunks;
    try {
        if (writes.size() > std::numeric_limits<unsigned>::max()/7u) return false;
        std::map<std::array<int,3>,size_t> indices;
        j.blast_cells.reserve(writes.size());
        for (size_t i=0;i<writes.size();++i) {
            const auto& [pos,type]=writes[i];
            if (pos.y<Config::world_min_y || pos.y>Config::world_max_y) return false;
            const auto [it,inserted]=indices.try_emplace({pos.x,pos.y,pos.z},j.blast_cells.size());
            if (inserted) { Pair_Edit_Cell e{}; e.pos=pos; j.blast_cells.push_back(e); }
            auto& e=j.blast_cells[it->second];
            e.new_type=type;
            e.target_meta=metadata?(*metadata)[i]:0;
        }
        j.count=j.blast_cells.size();
        chunks.resize(j.count);
        std::map<Chunk*,std::set<Block_Types>> targets;
        std::map<Chunk*,size_t> target_metadata;
        const auto& registry=Block_Registry::get_instance();
        const auto* sky=registry.sky_transparent_table();
        const auto* transparent=registry.sky_transparent_table();
        size_t changed=0, chest_count=0;
        for(size_t i=0;i<j.count;++i) {
            auto& e=j.blast_cells[i];
            e.chunk=get_chunk_coords_for_world(e.pos.x,e.pos.y,e.pos.z);
            e.local=e.pos-e.chunk*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            auto* chunk=chunks[i]=get_chunk(e.chunk.x,e.chunk.y,e.chunk.z);
            if (!chunk) return false;
            e.old_type=chunk->get_block(e.local.x,e.local.y,e.local.z);
            // Do not silently destroy or create containers / active block entities.
            if (block_entity_type_for(e.old_type)!=Block_Entity_Type::None ||
                m_block_entities.contains(e.pos)) return false;
            const auto entity_type=block_entity_type_for(e.new_type);
            if (entity_type!=Block_Entity_Type::None) {
                if (entity_type!=Block_Entity_Type::Chest || !prepared_chests ||
                    !prepared_chests->contains(e.pos)) return false;
                const auto& chest=prepared_chests->at(e.pos);
                if (chest.type!=Block_Entity_Type::Chest || chest.slots.size()!=Block_Entity_Slots::chest) return false;
                ++chest_count;
            }
            e.changed=e.old_type!=e.new_type || chunk->get_meta(e.local.x,e.local.y,e.local.z)!=e.target_meta;
            if (!e.changed) continue;
            ++changed;
            auto [it,first]=targets.try_emplace(chunk);
            e.save_first=first;
            it->second.insert(e.new_type);
            if(e.target_meta)++target_metadata[chunk];
            e.sky_changed=sky[static_cast<Block_ID>(e.old_type)]!=sky[static_cast<Block_ID>(e.new_type)];
            e.light_changed=transparent[static_cast<Block_ID>(e.old_type)]!=transparent[static_cast<Block_ID>(e.new_type)] ||
                get_block_props(e.old_type).light_emission!=get_block_props(e.new_type).light_emission;
            if (e.sky_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light))
                (void)m_light_system.sunlight_height_at(e.pos.x,e.pos.z);
        }
        if (prepared_chests && (prepared_chests->size()!=chest_count ||
            !Prepared_Chest_Publication::prepare(m_block_entities,*prepared_chests))) return false;
        if (!changed) return true;
        if (changed>out_changed.max_size()-out_changed.size()) return false;
        out_changed.reserve(out_changed.size()+changed);
        // Distinct IDs are prepared once per chunk. Never reuse an empty slot
        // reserved for a different ID earlier in this same transaction.
        for (const auto& [chunk,ids]:targets) {
            const auto stored=target_metadata.find(chunk);
            const size_t meta_slots=stored==target_metadata.end()?0:stored->second;
            for (const auto id:ids) chunk->prepare_pair_write(id,meta_slots,false);
        }
    } catch (const std::bad_alloc&) { return false; }
    m_pair_edit=std::move(j);
    for(size_t i=0;i<m_pair_edit->count;++i) {
        const auto& e=m_pair_edit->cell(i);
        if(!e.changed) continue;
        chunks[i]->set_block(e.local.x,e.local.y,e.local.z,e.new_type);
        chunks[i]->set_meta(e.local.x,e.local.y,e.local.z,e.target_meta);
        out_changed.push_back(e.pos);
    }
    // All grid writes and detached map nodes are prepared. Publish chests in
    // structure order before any lighting, mesh or listener observes the edit.
    if (prepared_chests) for (const auto& e:m_pair_edit->blast_cells)
        if (prepared_chests->contains(e.pos))
            Prepared_Chest_Publication::publish(m_block_entities,*prepared_chests,e.pos);
    (void)resume_pair_edit();
    return true;
}

bool Chunk_Manager::resume_pair_edit(size_t max_blast_visits) noexcept {
    if (!m_pair_edit) return true;
    // Fixed storage, one phase at a time. Retries are conservative invalidations;
    // notifications which throw internally may be delivered again.
    constexpr unsigned phases=7;
    try {
        auto& j=*m_pair_edit;
        size_t visits=0;
        while (j.cursor<j.count*phases) {
            if (j.blast() && visits++>=max_blast_visits) return false;
            const size_t cell=j.cursor%j.count;
            const auto& e=j.cell(cell);
            const unsigned phase=static_cast<unsigned>(j.cursor/j.count);
            const auto& p=e.pos; const auto& c=e.chunk; const auto& l=e.local;
            if (e.changed) switch (phase) {
                case 0:
                    drop_surface_preview(c.x,c.z);
                    if (shared_chest_block(e.old_type)||shared_chest_block(e.new_type))
                        refresh_chest_visual_neighbors(p);
                    for (int dz=-1;dz<=1;++dz) for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                        if ((dx<0 && l.x!=0)||(dx>0 && l.x!=Config::chunk_size-1)||
                            (dy<0 && l.y!=0)||(dy>0 && l.y!=Config::chunk_height-1)||
                            (dz<0 && l.z!=0)||(dz>0 && l.z!=Config::chunk_size-1)) continue;
                        request_urgent_mesh_rebuild(c.x+dx,c.y+dy,c.z+dz);
                    }
                    break;
                case 1:
                    if (e.old_type!=e.new_type) {
                        m_light_system.remove_light_source(p,e.old_type);
                        m_light_system.add_light_source(p,e.new_type);
                    }
                    break;
                case 2: if (e.light_changed) m_light_system.queue_local_block_light_edit(p.x,p.y,p.z); break;
                case 3: if (e.sky_changed) m_light_system.queue_sunlight_edit(p.x,p.y,p.z); break;
                case 4: m_fluids.notify_changed(*this,p); break;
                case 5: if (j.notify_listener && m_block_change_listener) m_block_change_listener(p,std::nullopt); break;
                case 6: {
                    // The first changed cell's snapshot contains all edits to this chunk.
                    if (j.blast()) { if (!e.save_first) break; }
                    else {
                        bool saved=false;
                        for (size_t i=0;i<cell;++i)
                            if (j.cells[i].changed && j.cells[i].chunk==c) { saved=true; break; }
                        if (saved) break;
                    }
                    const Chunk* chunk=get_chunk(c.x,c.y,c.z);
                    if (!chunk || !save_chunk_to_disk(*chunk)) return false;
                    break;
                }
            }
            ++j.cursor;
        }
        m_pair_edit.reset();
        return true;
    } catch (...) { return false; }
}

void Chunk_Manager::set_blocks_world_batch(const std::vector<std::pair<glm::ivec3, Block_Types>>& writes,
                                           std::vector<glm::ivec3>& out_changed, const std::vector<uint8_t>* metadata) {
    if (metadata && metadata->size()!=writes.size()) return;
    const auto* sky_transparent=Block_Registry::get_instance().sky_transparent_table();
    // Несколько клеток одной массовой операции часто лежат в одном чанке.
    // Сохраним каждый затронутый чанк один раз после завершения пакетного изменения.
    std::unordered_set<Chunk*> chunks_to_save;
    std::unordered_set<glm::ivec3,Chunk_Key_Hash> dirty_meshes;

    for (size_t i=0;i<writes.size();++i) {
        const auto& [pos,type]=writes[i];
        if (pair_edit_contains(pos)) continue;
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
        if (block_entity_type_for(old_type)!=block_entity_type_for(type)) {
            // Do not reintroduce a partially registered entity via the legacy
            // best-effort batch API. Reserve the result slot before committing.
            out_changed.reserve(out_changed.size()+1);
            if (set_block_world(pos.x,pos.y,pos.z,type,metadata?(*metadata)[i]:0)) out_changed.push_back(pos);
            continue;
        }
        if (old_type == type && (!metadata || chunk->get_meta(lx,ly,lz)==(*metadata)[i])) continue;
        const bool sky_opacity_changed = sky_transparent[static_cast<Block_ID>(old_type)] !=
                                         sky_transparent[static_cast<Block_ID>(type)];
        if (sky_opacity_changed && (!m_world_generator || m_world_generator->get_dimension().has_sky_light)) {
            // Сохраняем старую высоту до первого блока пакетной операции в этой X/Z-колонке.
            (void)m_light_system.sunlight_height_at(pos.x, pos.z);
        }
        const auto old_meta=chunk->get_meta(lx,ly,lz);
        if (metadata) chunk->prepare_meta_write(lx,ly,lz,(*metadata)[i]);
        const bool geometry_changed = chunk->set_block(lx, ly, lz, type);
        const bool meta_changed=metadata && chunk->get_meta(lx,ly,lz)!=(*metadata)[i];
        if(meta_changed)chunk->set_meta(lx,ly,lz,(*metadata)[i]);
        if (shared_chest_block(type) && meta_changed) refresh_chest_visual_neighbors(pos);
        // Entity-type transitions were handled by the transactional setter.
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
        if (old_type != type) {
            m_light_system.remove_light_source(pos,old_type);
            m_light_system.add_light_source(pos,type);
        }

        // Light_System already coalesces edits by sky column and local tile.
        m_light_system.block_changed(pos,old_type,type,false);
        if(sky_opacity_changed)m_light_system.queue_sunlight_edit(pos.x,pos.y,pos.z);

        m_fluids.notify_changed(*this, pos);
        out_changed.push_back(pos);
        if(old_type!=type||meta_changed)drop_surface_preview(cx,cz);
        if(m_block_change_listener&&(old_type!=type||meta_changed))m_block_change_listener(pos,Old_Block{old_type,old_meta});
    }

    for(const auto& p:dirty_meshes) request_urgent_mesh_rebuild(p.x,p.y,p.z);

    // После пакетной операции в очередь попадает только последний снимок каждого чанка.
    for (Chunk* chunk : chunks_to_save) {
        if (chunk && !save_chunk_to_disk(*chunk)) {
            const glm::ivec3 key{chunk->get_chunk_x(), chunk->get_chunk_y(), chunk->get_chunk_z()};
            if (!m_fluid_save_pending.contains(key.x, key.y, key.z)) {
                m_fluid_save_pending.insert(key.x, key.y, key.z);
                m_fluid_save_queue.push_back(key);
            }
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

uint8_t Chunk_Manager::get_light_world(int wx,int wy,int wz) const {return m_light_system.get_light_world(wx,wy,wz);}
uint8_t Chunk_Manager::get_packed_light_world(int wx,int wy,int wz) const {return m_light_system.get_packed_light_world(wx,wy,wz);}
int Chunk_Manager::get_rift_sensor_sky(glm::ivec3 p) const {return m_light_system.get_rift_sensor_sky(p);}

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
    if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.is_owner()) return; // graphics owner only
    if(runtime==m_vk_worldgen_runtime)return;
    m_vk_worldgen_ready.store(false);
    if(!runtime) m_gpu_disabled.store(true);
    if(m_vk_worldgen){
        m_vk_worldgen.reset(); // finish only this submission before borrowed device is destroyed
        if(m_gpu_active && m_gpu_active->dispatched_vulkan) finish_gpu_cpu_fallback();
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
    if (!enabled) {
        clear_deferred_interior();clear_exact_visual();clear_surface_previews();
        m_surface_verified_columns.clear();m_surface_refined_columns.clear();m_far_fluid_visual_holds={};
        drain_gpu_generation_stop(true);
        prune_gpu_generation_claims(true);
        // Far jobs skipped by the former GPU policy must be rediscovered even
        // if the player stays in the same chunk after switching renderers.
        m_column_backlog_generation=0;
        m_load_backlog=true;
    }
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
        m_vulkan_resident_cache.reserve(get_loaded_count()+m_exact_visual.size());
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk){
            if (m_chunk_arrival.visible(key)) m_vulkan_resident_cache.push_back({key,nullptr,chunk->get_mesh_version()});
        });
        m_exact_visual.for_each([&](const auto& k,const auto& image){
            if(!get_chunk(k.x,k.y,k.z))m_vulkan_resident_cache.push_back({{k.x,k.y,k.z},nullptr,image->meshVersion});
        });
        m_vulkan_resident_epoch=m_chunk_set_epoch;
    }
    return m_vulkan_resident_cache;
}

std::vector<Renderable_Chunk> Chunk_Manager::get_renderable_chunks(
    const Frustum* frustum,
    const glm::vec3* camera_position,
    int flora_render_distance_chunks,
    bool spectator,
    bool retain_offscreen
) {
    OC_ZONE("ChunkMgr::get_renderable_chunks");
    (void)spectator;
    // CPU performs only a whole-chunk frustum test. GPU section/meshlet bounds belong to
    // the active COW generation and are more accurate; CPU-side section filtering based on
    // a newer not-yet-uploaded mesh can otherwise hide the previous complete generation.

    std::vector<Renderable_Chunk> result;
    result.reserve(retain_offscreen ? get_loaded_count() : m_loaded_cache.size() / 2 + 16);
    m_visible_chunks.clear();

    // Все загруженные чанки, в том числе пустые: через пустой воздух обзор идёт дальше, и без них
    // обход секций оборвался бы.
    if (m_loaded_cache_epoch != m_chunk_set_epoch || m_loaded_cache.size() != get_loaded_count()) {
        m_loaded_cache.clear();
        m_loaded_cache.reserve(get_loaded_count());
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
            if (m_chunk_arrival.visible(key)) m_loaded_cache.emplace_back(key, chunk.get());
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

        Renderable_Chunk renderable{key, chunk->get_mesh_handle(), chunk->get_mesh_version()};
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

        const bool visible = !frustum || frustum->intersects_chunk(key, Config::chunk_size, Config::chunk_height);
        if (!visible && !retain_offscreen) continue;

        const int wanted_lod = visible ? desired_lod_stride(key.x, key.y, key.z, meshes.lod_stride) : meshes.lod_stride;
        if (visible && wanted_lod != meshes.lod_stride &&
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

        result.push_back(std::move(renderable));
        if (visible) m_visible_chunks.insert(key.x, key.y, key.z);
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
    clear_deferred_interior();clear_exact_visual();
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

    // Mark existing border meshes. Missing chunks are admitted incrementally
    // by the Generating phase, which already enforces the in-flight limit.
    // Enqueuing the whole capture here bypassed that limit entirely.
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
                }
            }
        }
    }

    m_capture.phase = static_cast<int>(Capture_Phase::Generating);
    LOG_INFO("Capture region: " + std::to_string(m_capture.chunks_total) + " chunks planned");
}

void Chunk_Manager::pump_capture_region() {
    if (!capture_active()) return;
    refresh_host_work_budget();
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
        if (m_chunk_arrival.pending() || m_chunk_arrival_waiting.chunk) return;
        size_t loaded = 0;
        size_t retries = 0;
        const int side = m_capture.side;
        const int origin_cx = m_capture.center_cx - m_capture.radius;
        const int origin_cz = m_capture.center_cz - m_capture.radius;
        for (int z = 0; z < side; ++z) {
            for (int x = 0; x < side; ++x) {
                const size_t index = static_cast<size_t>(z) * side + static_cast<size_t>(x);
                for (int cy = m_capture.bottom_cy[index]; cy <= m_capture.top_cy[index]; ++cy) {
                    const int cx=origin_cx+x, cz=origin_cz+z;
                    if (is_chunk_loaded(cx,cy,cz)) ++loaded;
                    else if (retries<32 && m_requested_chunks.size()<max_inflight_chunks() &&
                             !m_requested_chunks.contains(cx,cy,cz)) {
                        ++retries;
                        enqueue_chunk_load(cx,cy,cz);
                    }
                }
            }
        }
        if (loaded >= m_capture.chunks_total) {
            m_capture.lighting_columns_total = m_light_system.pending_sky_columns();
            m_capture.phase = static_cast<int>(Capture_Phase::Lighting);
        }
        return;
    }

    if (phase == Capture_Phase::Lighting) {
        // Небесный свет — пачками по колонкам; каждая пачка помечает затронутые меши грязными.
        if (m_light_system.advance_capture(capture_sky_columns_per_frame)) {
            // Меши строятся один раз, после того как весь свет посчитан.
            size_t dirty = 0;
            m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
                if (m_chunk_arrival.visible(key) && chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
            });
            m_capture.dirty_at_meshing_start = std::max<size_t>(dirty, 1);
            m_capture.phase = static_cast<int>(Capture_Phase::Meshing);
        }
        return;
    }

    if (phase == Capture_Phase::Meshing) {
        collect_finished_mesh_jobs();
        flush_urgent_mesh_rebuilds();
        rebuild_dirty_chunks();

        size_t dirty = 0;
        m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
            if (m_chunk_arrival.visible(key) && chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
        });
        if (dirty == 0 && m_pending_mesh_rebuilds.empty() && m_mesh_rebuild_requeue.empty() &&
            m_urgent_mesh_list.empty()) {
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
            const float left = static_cast<float>(m_light_system.pending_sky_columns());
            status.chunks_loaded = m_capture.chunks_total;
            status.progress = 0.65f + 0.05f * std::clamp(1.0f - left / total, 0.0f, 1.0f);
            break;
        }
        case Capture_Phase::Meshing: {
            size_t dirty = 0;
            m_chunks.for_each([&](const glm::ivec3& key, const Chunk_Ptr& chunk) {
                if (m_chunk_arrival.visible(key) && chunk->is_mesh_dirty() && capture_plan_contains(key)) ++dirty;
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

std::vector<Chunk_Manager::Visual_Block_Light> Chunk_Manager::collect_visual_block_lights(const glm::vec3& eye,size_t max_lights) const { return m_light_system.collect_visual_block_lights(eye,max_lights); }
std::vector<Torch_Flame::Emitter> Chunk_Manager::collect_torch_flames(glm::vec3 eye) const { return m_light_system.collect_torch_flames(eye); }
