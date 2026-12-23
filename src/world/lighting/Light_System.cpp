#include "world/lighting/Local_Block_Light_Cache.h"
#include "utils/profiling/Mesh_Trace.h"
#include "world/lighting/Chunk_Sky_Light.h"
#include "world/lighting/Light_System.h"
#include "world/lighting/Light_Live_Sky_Proof.h"
#include "world/lighting/Light_Optical_Digest.h"
#include "world/lighting/Light_Saved_Roofs.h"
#include "world/storage/Chunk_IO.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Sky_Light_Rules.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Generation_Sky.h"
#include <utility>
#include "world/logic/Rift_Sensor_Sky.h"
#include "utils/profiling/Profiler.h"
#include "utils/logging/Logger.h"
#include <cmath>
#include <bit>
#include <algorithm>

namespace {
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

    inline Voxel_Cursor cursor_at(Chunk_Manager& mgr, int wx, int wy, int wz) {
        const int cx = floor_div_chunk(wx, Config::chunk_size);
        const int cy = floor_div_chunk(wy, Config::chunk_height);
        const int cz = floor_div_chunk(wz, Config::chunk_size);
        return {cx, cy, cz, wx - cx * Config::chunk_size, wy - cy * Config::chunk_height,
                wz - cz * Config::chunk_size, mgr.get_chunk(cx, cy, cz)};
    }

    // Scratch relight callbacks run synchronously within one world-owner
    // slice. Cache resident and absent chunks only for that slice, never
    // across an arrival, eviction or world switch.
    struct Light_Slice_Chunks {
        struct Entry { glm::ivec3 key{}; Chunk* chunk=nullptr; bool valid=false; };
        std::array<Entry,8> entries{};

        Voxel_Cursor at(Chunk_Manager& mgr,int x,int y,int z) {
            const int cx=floor_div_chunk(x,Config::chunk_size);
            const int cy=floor_div_chunk(y,Config::chunk_height);
            const int cz=floor_div_chunk(z,Config::chunk_size);
            auto& e=entries[(unsigned(cx)&1u)|((unsigned(cy)&1u)<<1u)|((unsigned(cz)&1u)<<2u)];
            if(!e.valid || e.key.x!=cx || e.key.y!=cy || e.key.z!=cz)
                e={glm::ivec3{cx,cy,cz},mgr.get_chunk(cx,cy,cz),true};
            return {cx,cy,cz,x-cx*Config::chunk_size,y-cy*Config::chunk_height,
                    z-cz*Config::chunk_size,e.chunk};
        }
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
    static constexpr int k_dx6[6] = {1, -1, 0, 0, 0, 0};
    static constexpr int k_dy6[6] = {0, 0, 1, -1, 0, 0};
    static constexpr int k_dz6[6] = {0, 0, 0, 0, 1, -1};
    Initial_Sky_Cache::Context initial_sky_context(const Chunk& chunk,const World_Generator& gen) {
        const auto& dim=gen.get_dimension();
        const uint32_t flags=uint32_t(dim.terrain)|(uint32_t(dim.ground)<<8)|
            (uint32_t(dim.has_sky_light)<<9)|(uint32_t(dim.single_biome)<<10)|
            (uint32_t(dim.rivers)<<11)|(uint32_t(dim.sky_islands)<<12)|
            (uint32_t(gen.get_hydrology_revision()==2)<<13);
        return {{gen.get_seed(),gen.get_generation_algorithm(),uint32_t(gen.get_dimension_id()),
            uint32_t(gen.get_biome()),flags,uint32_t(chunk.get_chunk_x()),uint32_t(chunk.get_chunk_y()),
            uint32_t(chunk.get_chunk_z())},gen.get_generation_folder()};
    }
    std::span<const bool> sky_optics() {
        const auto& registry=Block_Registry::get_instance();
        return {registry.sky_transparent_table(),registry.id_capacity()};
    }
}

Initial_Sky_Cache::Snapshot Light_System::make_initial_sky_cache(const Chunk& chunk,const World_Generator& gen) {
    if(!gen.get_dimension().has_sky_light)return {};
    return Initial_Sky_Cache::encode(initial_sky_context(chunk,gen),chunk.get_blocks().palette(),
                                     sky_optics(),chunk.get_light_grid());
}

    void Light_System::init_chunk_sky_light(Chunk& chunk, const World_Generator& generator, bool known_open_sky,
                              const int* prepared_terrain_heights) {
        OC_ZONE("ChunkWorker::initial skylight");
        const Dimension_Info& dim = generator.get_dimension();
        auto cached=chunk.take_initial_sky_cache();
        if (!dim.has_sky_light) return;
        // Only disk/generation initialization: never use a seed to overwrite a
        // resolved resident light grid. Arrival still reconciles neighbours.
        if(cached && !known_open_sky){
            try {
                if(chunk.restore_initial_sky_cache(*cached,initial_sky_context(chunk,generator),sky_optics()))return;
            } catch(const std::bad_alloc&) {} // optional cache, normal seed calculation below
        }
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
        if (min_top >= chunk_top) return;   // весь чанк ниже самой низкой поверхности: свет 0
        if (max_top < base_y) {             // весь чанк выше самой высокой
            chunk.set_all_sky_light(15u, faces);
            return;
        }
        chunk.set_initial_direct_sky(std::span<const uint32_t>(cutoffs),
                                     base_y);
        chunk.compact_light();
    }


// Worker-owned chunks only. All cross-chunk propagation is still reconciled
// by the owner. A cache miss never imports a previous resident light field.
void Light_System::initialize_worker_light(Chunk& chunk,const World_Generator& generator,
                                          bool known_open_sky,const int* prepared_terrain_heights,bool capture_cache,bool skip_local) {
    OC_ZONE("LightWorker::initialize light");
    namespace Cache=Local_Block_Light_Cache;
    auto previous=chunk.take_initial_sky_cache();
    Cache::Parts parts{};
    const bool wrapped=previous&&Cache::split(*previous,parts);
    // A complete saved sky already includes the direct component. On a
    // rejected candidate finish_arrival rebuilds the seed before publication.
    if(!chunk.has_resolved_sky_candidate()){
        if(wrapped){
            if(!parts.sky.empty())try{chunk.set_worker_light_cache(std::make_shared<const Cache::Bytes>(parts.sky.begin(),parts.sky.end()));}
            catch(const std::bad_alloc&){}
        }else if(previous&&Initial_Sky_Cache::has_magic(*previous))chunk.set_worker_light_cache(previous);
        init_chunk_sky_light(chunk,generator,known_open_sky,prepared_terrain_heights);
    }
    const auto& registry=Block_Registry::get_instance();
    const auto& palette=chunk.get_blocks().palette();
    const std::span<const uint8_t> emission(registry.light_emission_table(),registry.id_capacity());
    const auto transparent=sky_optics();
    static thread_local std::array<Block_ID,Cache::count> blocks;
    bool unpacked=false;
    // Every privately constructed chunk can participate in a live proof, not
    // just the disk-batch path. Never repeat the hash when already supplied.
    if(!chunk.optical_digest()){
        try{
            Light_Optical_Digest::Digest digest;
            if(!chunk.get_blocks().any_used_block([&](Block_ID id){return !registry.is_known(id);})&&
                Light_Optical_Digest::fingerprint(chunk.get_blocks(),transparent,emission,digest,blocks,&unpacked))
                chunk.set_optical_digest(digest);
        }catch(const std::bad_alloc&){} // optional proof, ordinary lighting still works
    }
    if(known_open_sky)return; // definitely-air shortcut, not a general direct seed
    Initial_Sky_Cache::Snapshot sky;
    if(capture_cache){
        try{sky=make_initial_sky_cache(chunk,generator);}catch(const std::bad_alloc&){}
        chunk.set_worker_light_cache(sky);
    }
    if(!chunk.get_blocks().any_used_block([&](Block_ID id){return id<emission.size()&&emission[id]!=0;}))return;
    // A dense temporary is only needed for chunks that actually emit light.
    // Worker allocation failure falls back to the original owner seed path.
    try{
        static thread_local Cache::Levels levels;
        if(!wrapped||!Cache::restore_local(parts,palette,transparent,emission,levels)){
            if(skip_local)return; // resolved candidate or normal owner seeding on rejection
            if(!unpacked)chunk.get_blocks().unpack(blocks.data());
            OC_ZONE("LightWorker::solve local block light");
            Cache::solve(blocks,transparent,emission,levels);
        }
        chunk.assign_worker_local_block_light(levels);
        // Reuse the already decoded exact local contribution. If it equals
        // the complete field, no subset of absent neighbours can affect it.
        // No additional local solve is performed just to prove this shortcut.
        if(auto candidate=chunk.take_resolved_light_candidate()){
            Resolved_Light_Proof::allow_absent_if_local_matches(*candidate,levels);
            chunk.set_resolved_light_candidate(std::move(candidate));
        }
        try{if(capture_cache)if(auto cached=Cache::encode_local(sky,palette,transparent,emission,levels))chunk.set_worker_light_cache(std::move(cached));}
        catch(const std::bad_alloc&){}
    }catch(const std::bad_alloc&){}
}


void Light_System::initialize_disk_worker_light(Chunk& chunk,const World_Generator& generator,
        Chunk_IO& io,const std::shared_ptr<Region_File>& region,
        Initial_Sky_Cache::Snapshot resolved,Initial_Sky_Cache::Snapshot sky) {
    OC_ZONE("LightWorker::restore disk light");
    namespace R=Resolved_Block_Light_Cache;
    const auto& registry=Block_Registry::get_instance();
    // Compute once on the private worker snapshot, not on the tick thread.
    try{
        R::Digest digest;
        static thread_local std::array<Block_ID,Resolved_Light_Proof::Levels{}.size()> dense;
        bool unpacked=false;
        if(!chunk.get_blocks().any_used_block([&](Block_ID id){return !registry.is_known(id);})&&
           Light_Optical_Digest::fingerprint(chunk.get_blocks(),sky_optics(),
               {registry.light_emission_table(),registry.id_capacity()},digest,dense,&unpacked)){
            chunk.set_optical_digest(digest);
            static thread_local Resolved_Light_Proof::Candidate scratch;
            const Region_File::Resolved_Light_Input input{std::move(resolved),digest};
            const auto status=io.read_resolved_block_light(region,
                {chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()},
                scratch.levels,&scratch.stamp,false,&input);
            if(status!=Region_File::Resolved_Light_Result::Unavailable&&scratch.stamp.optics[0]==digest){
                scratch.safe_absent=Resolved_Light_Proof::safe_absent_mask(scratch.stamp,scratch.levels,R::opaque_zero_digest());
                chunk.set_resolved_light_candidate(std::make_unique<Resolved_Light_Proof::Candidate>(scratch));
            }
            // Restore-only: a miss is calculated by the normal Light_System
            // path, never by a disk-side solver.
            if(generator.get_dimension().has_sky_light&&sky){
                static thread_local Resolved_Sky_Proof::Candidate sky_scratch;
                const Region_File::Resolved_Light_Input sky_input{std::move(sky),digest};
                const auto sky_status=io.read_resolved_sky_light(region,
                    {chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()},sky_scratch.levels,true,
                    &sky_scratch.stamp,false,&sky_input);
                if(sky_status!=Region_File::Resolved_Light_Result::Unavailable){
                    sky_scratch.column_only=Light_Live_Sky_Proof::saturated(chunk.get_blocks(),sky_optics(),sky_scratch.levels,
                        unpacked?std::span<const Block_ID>(dense):std::span<const Block_ID>{},
                        Light_Live_Sky_Proof::world_cells(sky_scratch.stamp.center));
                    chunk.set_resolved_sky_candidate(std::make_unique<Resolved_Sky_Proof::Candidate>(sky_scratch));
                }
            }
        }
    }catch(const std::bad_alloc&){} // optional cache: fall back to normal light
    // If rejected by the owner, the normal arrival source pass seeds the
    // chunk. Never publish unvalidated external light from a worker.
    initialize_worker_light(chunk,generator,false,nullptr,false,chunk.has_resolved_light_candidate());
    // A later edit can invalidate even a warm sky hit. Keep the heights
    // needed for that edit if the upper chunks are still off screen.
    prepare_saved_roofs(chunk,generator,region);
}

void Light_System::prepare_saved_roofs(Chunk& chunk,const World_Generator& gen,
        const std::shared_ptr<Region_File>& region){
    if(!region||!gen.get_dimension().has_sky_light)return;
    try{
        const auto& registry=Block_Registry::get_instance();
        chunk.set_worker_roofs(Light_Saved_Roofs::read(*region,
            {chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()},sky_optics(),
            {registry.light_emission_table(),registry.id_capacity()}));
    }catch(const std::bad_alloc&){} // The ordinary seed remains available.
}

void Light_System::install_saved_roofs(Chunk& chunk){
    const auto saved=chunk.take_worker_roofs();
    if(!saved)return;
    using namespace Resolved_Sky_Proof;
    std::array<Position,Config::world_height_chunks> keys;
    std::array<Digest,Config::world_height_chunks> current;
    std::array<size_t,Config::world_height_chunks> indices;
    const int x=chunk.get_chunk_x(),z=chunk.get_chunk_z();
    const auto column=sunlight_column_key(x,z);
    auto found=m_sunlight_heightmap.find(column);
    size_t n=0;
    for(size_t i=0;i<saved->layers.size();++i){
        const auto p=saved->layers[i].position;
        if(p[0]!=x||p[2]!=z||p[1]<=chunk.get_chunk_y()||!valid(p)||n==keys.size())return;
        if(owner.get_chunk(x,p[1],z))continue;
        if(found!=m_sunlight_heightmap.end()&&found->second.evicted_roofs.find(p[1]))continue;
        keys[n]=p;indices[n++]=i;
    }
    if(!n||!sample_saved_optics({keys.data(),n},{current.data(),n}))return;
    try{
        auto& map=m_sunlight_heightmap[column];
        for(size_t i=0;i<n;++i){
            const auto& layer=saved->layers[indices[i]];
            if(current[i]!=layer.optics)continue;
            map.evicted_roofs.remember(layer.position[1],layer.tops,layer.optics);
            map.top_valid=false;
        }
    }catch(const std::bad_alloc&){}
}

bool Light_System::finish_arrival(Chunk& chunk,glm::ivec3 key){
    OC_ZONE("LightSystem::finish arrival");
    const bool tracing=Mesh_Trace::on();
    const auto started=tracing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const bool deferred_block=tracing && chunk.has_resolved_light_candidate();
    install_saved_roofs(chunk);
    const bool deferred_sky=chunk.has_resolved_sky_candidate();
    const bool sky=adopt_resolved_sky_arrival(chunk);
    const bool has_sky=owner.m_world_generator && owner.m_world_generator->get_dimension().has_sky_light;
    std::array<Chunk*,6> neighbors{};
    for(int face=0;face<6;++face){
        const auto d=Chunk_Sky_Light::offsets[face];
        neighbors[face]=owner.get_chunk(key.x+d.x,key.y+d.y,key.z+d.z);
    }
    if(has_sky && !sky){
        // Generation, disk reads and GPU material promotions all meet here,
        // before the first mesh or GPU snapshot can see the worker seed.
        if(deferred_sky)init_chunk_sky_light(chunk,*owner.m_world_generator,false);
        std::array<bool,6> faces{};
        Chunk_Sky_Light::solve(chunk,neighbors,sky_optics().data(),{},key.y*Config::chunk_height,faces);
    }
    const bool block=adopt_resolved_arrival(chunk);
    if(!block||(!sky&&has_sky))note_light_checkpoint(key);
    // Only the published field can affect a neighbour's seam. The private
    // worker seed may differ from the final restored sky or block light.
    for(int face=0;face<6;++face){
        auto* near=neighbors[face];
        if(!near)continue;
        const auto d=Chunk_Sky_Light::offsets[face];
        const glm::ivec3 p{key.x+d.x,key.y+d.y,key.z+d.z};
        if(has_sky && Chunk_Sky_Light::can_light_neighbor(chunk,*near,face,sky_optics().data()))
            m_pending_sky_seams.insert(p);
        if((!owner.m_vulkan_primary||owner.capture_active()) && light_face_nonzero(chunk.get_light_grid(),face))
            near->mark_light_dirty();
    }
    if(tracing){
        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-started).count();
        Mesh_Trace::point("org_light",key,block,sky,has_sky);
        const unsigned raw=chunk.take_disk_trace_channels();
        if(raw){
            // Low bit block, next bit sky. Bit 2 of accepted means sky enabled.
            const unsigned candidates=unsigned(deferred_block)|(unsigned(deferred_sky)<<1);
            const unsigned accepted=unsigned(block)|(unsigned(sky)<<1)|(unsigned(has_sky)<<2);
            Mesh_Trace::point("disk_light_owner",key,elapsed,(raw&3u)|(candidates<<2),accepted);
        }
    }
    return sky||block;
}

bool Light_System::sample_saved_optics(std::span<const Resolved_Sky_Proof::Position> keys,
                                        std::span<Resolved_Sky_Proof::Digest> out){
    // The owner cannot wait for a worker or trust a stale worker snapshot.
    // A private arrival and a GPU claim are both stronger than disk data.
    for(const auto p:keys)
        if(owner.m_chunks.contains(p[0],p[1],p[2])||
           owner.m_gpu_chunk_claims.contains({p[0],p[1],p[2]}))return false;
    try{
        return owner.m_chunk_io->try_light_optics(owner.m_gpu_persistence_region,keys,out);
    }catch(...){return false;}
}

bool Light_System::adopt_resolved_arrival(Chunk& chunk){
    auto candidate=chunk.take_resolved_light_candidate();
    if(!candidate)return false;
    using namespace Resolved_Light_Proof;
    const D::Position center{chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()};
    std::array<D::Position,D::count> missing;
    std::array<Digest,D::count> expected,actual;
    std::array<bool,D::count> safe{};
    size_t n=0;
    if(!matches(candidate->stamp,center,[&](D::Position p,const Digest& digest,size_t i){
        if(p==center)return chunk.optical_digest()==digest;
        if(const auto* other=owner.get_chunk(p[0],p[1],p[2]))return other->optical_digest()==digest;
        // A newly committed emitter can appear even after a zero-field hit.
        // Only a confirmed absence can use the local lower-bound shortcut.
        safe[n]=(candidate->safe_absent&(uint32_t{1}<<i))!=0;
        missing[n]=p;expected[n++]=digest;return true;
    }))return false;
    if(n&&!sample_saved_optics({missing.data(),n},{actual.data(),n}))return false;
    for(size_t i=0;i<n;++i)
        if(actual[i]!=expected[i]&&!(safe[i]&&actual[i]==no_record))return false;
    // Keep the sky channel and the ordinary seam pass. No IO, worldgen or
    // halo scan on the simulation thread. Target is still private to arrival.
    try{chunk.assign_resolved_block_light(candidate->levels);}
    catch(const std::bad_alloc&){return false;}
    return true;
}

std::optional<Resolved_Sky_Proof::Digest> Light_System::live_sky_dependency(
        const Chunk& chunk, Resolved_Sky_Proof::Position p, bool column_only) {
    using namespace Resolved_Sky_Proof;
    const Position center{chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()};
    if(p==center)return chunk.optical_digest();
    if(const auto* other=owner.get_chunk(p[0],p[1],p[2]))
        return other->optical_digest(); // unknown live data never falls back to history
    const auto it=m_sunlight_heightmap.find(sunlight_column_key(p[0],p[2]));
    if(it==m_sunlight_heightmap.end())return {};
    const auto digest=it->second.evicted_roofs.optics(p[1]);
    // A verified fully opaque, non-emitting halo chunk has no traversable
    // vertices. Its retained roof still blocks direct sky, so eviction does
    // not change the propagation graph. Other halo geometry is NOT safe.
    // A saturated target needs only its own roofs, even immediately above.
    if((column_only&&p[0]==center[0]&&p[2]==center[2]&&p[1]>center[1])||
        roof_only(center,p)||digest==Light_Optical_Digest::opaque_zero())return digest;
    return {};
}

// Gather absent layers in one bounded batch. Never substitute a disk
// digest for a live chunk whose block edits invalidated its optical proof.
std::optional<Resolved_Sky_Proof::Digest> Light_System::current_sky_proof(
        const Chunk& chunk,bool column_only,const Resolved_Sky_Proof::Stamp* expected){
    using namespace Resolved_Sky_Proof;
    const Position center{chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()};
    const auto count=column_only?column_dependency_count(center):dependency_count(center);
    if(!count||(expected&&(expected->center!=center||expected->optics.size()!=dependency_count(center))))return {};
    std::array<Position,max_dependencies> missing;
    std::array<uint16_t,max_dependencies> indices;
    std::array<Digest,max_dependencies> values,disk;
    size_t n=0;
    for(size_t i=0;i<count;++i){
        const auto j=column_only?column_index(i):i;
        const auto p=key_at(center,j);
        if(auto value=live_sky_dependency(chunk,p,column_only))values[i]=*value;
        else{
            if(p==center||owner.get_chunk(p[0],p[1],p[2]))return {};
            missing[n]=p;indices[n++]=uint16_t(i);continue;
        }
        if(expected&&values[i]!=expected->optics[j])return {};
    }
    if(n&&!sample_saved_optics({missing.data(),n},{disk.data(),n}))return {};
    for(size_t k=0;k<n;++k){
        const auto i=indices[k];values[i]=disk[k];
        if(expected&&values[i]!=expected->optics[column_only?column_index(i):i])return {};
    }
    return Light_Live_Sky_Proof::fingerprint({values.data(),count});
}

bool Light_System::adopt_resolved_sky_arrival(Chunk& chunk){
    auto candidate=chunk.take_resolved_sky_candidate();
    if(!candidate||!owner.m_world_generator||!owner.m_world_generator->get_dimension().has_sky_light)return false;
    const bool column_only=candidate->column_only;
    const auto proof=current_sky_proof(chunk,column_only,&candidate->stamp);
    if(!proof)return false;
    // Preserve the complete field across ALL later direct passes until actual
    // light writes or a changed/unknown optical dependency invalidate it.
    try{chunk.assign_resolved_sky_light(candidate->levels);}
    catch(const std::bad_alloc&){return false;}
    chunk.set_resolved_sky_direct_proof({*proof,column_only});
    return true;
}

bool Light_System::keep_resolved_sky_for_direct_pass(Chunk& chunk){
    const auto stamp=chunk.resolved_sky_direct_proof();
    if(!stamp)return false;
    using namespace Resolved_Sky_Proof;
    if(owner.m_world_generator&&owner.m_world_generator->get_dimension().has_sky_light){
        const auto actual=current_sky_proof(chunk,stamp->column_only);
        if(actual&&*actual==stamp->digest)return true;
    }
    chunk.clear_resolved_sky_direct_proof();
    return false;
}

uint8_t Light_System::get_light_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) {
        return 0;
    }
    const glm::ivec3 c = owner.get_chunk_coords_for_world(wx, wy, wz);
    const Chunk* chunk = std::as_const(owner).get_chunk(c.x, c.y, c.z);
    if (!chunk) {
        return 0;
    }
    const int lx = wx - c.x * Config::chunk_size;
    const int ly = wy - c.y * Config::chunk_height;
    const int lz = wz - c.z * Config::chunk_size;
    return chunk->get_light(lx, ly, lz);
}

uint8_t Light_System::get_packed_light_world(int wx, int wy, int wz) const {
    if (wy < Config::world_min_y || wy > Config::world_max_y) return 0;
    const glm::ivec3 c = owner.get_chunk_coords_for_world(wx, wy, wz);
    const Chunk* chunk = std::as_const(owner).get_chunk(c.x, c.y, c.z);
    if (!chunk) return 0;
    const int lx = wx - c.x * Config::chunk_size;
    const int ly = wy - c.y * Config::chunk_height;
    const int lz = wz - c.z * Config::chunk_size;
    return chunk->get_packed_light(lx, ly, lz);
}

int Light_System::get_rift_sensor_sky(glm::ivec3 origin) const {
    using Rift_Sensor_Sky::Cell;
    const bool* transparent=Block_Registry::get_instance().sky_transparent_table();
    const auto column_top=[&](int cx,int cz,int lx,int lz,int first_cy){
        // Читаются только резидентные копии. Не запрашиваем генерацию,
        // дисковый I/O и глобальный пересчёт визуального света.
        for(int cy=Config::world_max_chunk_y;cy>=first_cy;--cy){
            if(const auto* c=std::as_const(owner).get_chunk(cx,cy,cz)){
                const int top=c->get_column_top_opaque(lx,lz);
                if(top>=0)return cy*Config::chunk_height+top;
            }
        }
        return Config::world_min_y-1;
    };
    const auto start=owner.get_chunk_coords_for_world(origin.x,origin.y,origin.z);
    if(!std::as_const(owner).get_chunk(start.x,start.y,start.z))return 0;
    const int local_x=origin.x-start.x*Config::chunk_size;
    const int local_z=origin.z-start.z*Config::chunk_size;
    if(column_top(start.x,start.z,local_x,local_z,start.y)<origin.y)return 15;
    // Для теневой ветви высоту каждой посещённой колонки получаем один раз.
    // Прямой путь выше никогда не выделяет память и не обходит окрестность.
    constexpr int radius=14,side=2*radius+1;
    constexpr int16_t unset=std::numeric_limits<int16_t>::min();
    std::array<int16_t,side*side> tops;
    tops.fill(unset);
    const int bottom_cy=std::max(Config::world_min_chunk_y,
        floor_div_chunk(origin.y-radius,Config::chunk_height));
    return Rift_Sensor_Sky::sample(origin,[&](glm::ivec3 p){
        if(p.y>Config::world_max_y)return Cell::Sky;
        if(p.y<Config::world_min_y)return Cell::Closed;
        const auto c=owner.get_chunk_coords_for_world(p.x,p.y,p.z);
        const auto* chunk=std::as_const(owner).get_chunk(c.x,c.y,c.z);
        if(!chunk)return Cell::Closed;
        const int lx=p.x-c.x*Config::chunk_size,ly=p.y-c.y*Config::chunk_height,
                  lz=p.z-c.z*Config::chunk_size;
        if(!transparent[static_cast<Block_ID>(chunk->get_block(lx,ly,lz))])return Cell::Closed;
        auto& top=tops[(p.z-origin.z+radius)*side+p.x-origin.x+radius];
        if(top==unset)top=static_cast<int16_t>(column_top(c.x,c.z,lx,lz,bottom_cy));
        return p.y>top?Cell::Sky:Cell::Shaded;
    });
}
void Light_System::refresh_sunlight_height_column(int chunk_x, int chunk_z) {
    const uint64_t key = sunlight_column_key(chunk_x, chunk_z);
    auto column_it = m_sunlight_heightmap.try_emplace(key).first;
    Sunlight_Height_Column& column = column_it->second;
    const bool has_sky = owner.m_world_generator && owner.m_world_generator->get_dimension().has_sky_light;
    const bool has_ground = has_sky && owner.m_world_generator->get_dimension().ground;
    const int empty_height = Config::world_min_y - 1;

    // Resolve each vertical layer once. A previously observed evicted layer
    // contributes its exact roof, not the aggregate height of some other layer.
    std::array<Chunk*, Config::world_height_chunks> vertical_chunks{};
    std::array<const Chunk_Height_Map*, Config::world_height_chunks> evicted{};
    for (int cy = Config::world_min_chunk_y; cy <= Config::world_max_chunk_y; ++cy) {
        const size_t i=size_t(cy-Config::world_min_chunk_y);
        vertical_chunks[i]=owner.get_chunk(chunk_x,cy,chunk_z);
        if(!vertical_chunks[i])evicted[i]=column.evicted_roofs.find(cy);
    }

    if (has_ground && !column.generated_valid) {
        for (int z = 0; z < Config::chunk_size; ++z) {
            for (int x = 0; x < Config::chunk_size; ++x) {
                const int wx = chunk_x * Config::chunk_size + x;
                const int wz = chunk_z * Config::chunk_size + z;
                column.generated[static_cast<size_t>(z) * Config::chunk_size + x] = static_cast<int16_t>(
                    std::clamp(owner.m_world_generator->get_height(wx, wz), empty_height, Config::world_max_y));
            }
        }
        column.generated_valid = true;
    }

    // Only an unobserved procedural surface uses the generator estimate.
    // Do not carry forward the previous aggregate: it may contain a roof that
    // has since been removed in a different layer.
    column.top.fill(int16_t(empty_height));
    if(has_ground)for(size_t i=0;i<column.top.size();++i){
        const int cy=floor_div_chunk(column.generated[i],Config::chunk_height);
        if(cy>=Config::world_min_chunk_y&&cy<=Config::world_max_chunk_y){
            const size_t layer=size_t(cy-Config::world_min_chunk_y);
            if(!vertical_chunks[layer]&&!evicted[layer])column.top[i]=column.generated[i];
        }
    }
    alignas(64) std::array<int8_t,Chunk_Height_Map::count> local{};
    static_assert(Chunk_Height_Map::count==Config::chunk_size*Config::chunk_size);
    static_assert(Config::world_min_y>=INT16_MIN && Config::world_max_y+Config::chunk_height<=INT16_MAX);
    for(size_t i=0;i<vertical_chunks.size();++i){
        if(vertical_chunks[i])vertical_chunks[i]->unpack_opaque_tops(local);
        else if(evicted[i])evicted[i]->unpack(local);
        else continue;
        const int base=(int(i)+Config::world_min_chunk_y)*Config::chunk_height;
        Light_DOD::merge_opaque_tops(column.top.data(),local.data(),int16_t(base),local.size());
    }
    column.top_valid=true;
}

void Light_System::refresh_sunlight_height_cell(int cx,int cz,int lx,int lz) {
    auto it=m_sunlight_heightmap.find(sunlight_column_key(cx,cz));
    const bool has_ground=owner.m_world_generator && owner.m_world_generator->get_dimension().has_sky_light &&
        owner.m_world_generator->get_dimension().ground;
    if(it==m_sunlight_heightmap.end()||!it->second.top_valid||(has_ground&&!it->second.generated_valid)){
        refresh_sunlight_height_column(cx,cz);return;
    }
    auto& column=it->second;
    const size_t index=size_t(lz)*Config::chunk_size+lx;
    const int generated_cy=has_ground?floor_div_chunk(column.generated[index],Config::chunk_height):
        std::numeric_limits<int>::min();
    int top=Config::world_min_y-1;
    for(int cy=Config::world_min_chunk_y;cy<=Config::world_max_chunk_y;++cy){
        const Chunk* chunk=owner.get_chunk(cx,cy,cz);
        const auto* evicted=chunk?nullptr:column.evicted_roofs.find(cy);
        if(!chunk&&!evicted){
            if(cy==generated_cy)top=std::max(top,int(column.generated[index]));
            continue;
        }
        const int local=chunk?chunk->get_column_top_opaque(lx,lz):(*evicted)[index];
        if(local>=0)top=std::max(top,cy*Config::chunk_height+local);
    }
    column.top[index]=int16_t(top);
}

int Light_System::sunlight_height_at(int world_x, int world_z) {
    const int cx = floor_div_chunk(world_x, Config::chunk_size);
    const int cz = floor_div_chunk(world_z, Config::chunk_size);
    const uint64_t key = sunlight_column_key(cx, cz);
    auto it = m_sunlight_heightmap.find(key);
    if (it == m_sunlight_heightmap.end() || !it->second.top_valid) {
        refresh_sunlight_height_column(cx, cz);
        it = m_sunlight_heightmap.find(key);
    }
    const int lx = world_x - cx * Config::chunk_size;
    const int lz = world_z - cz * Config::chunk_size;
    return it->second.top[static_cast<size_t>(lz) * Config::chunk_size + lx];
}

void Light_System::queue_sunlight_rebuild(int chunk_x, int chunk_z) {
    // Nether and End have no sunlight. A full-column skylight pass in those
    // dimensions is pure wasted work (many thousands of voxels per arrival).
    if (owner.m_world_generator && !owner.m_world_generator->get_dimension().has_sky_light) return;
    m_columns_pending_sky_recompute.insert(sunlight_column_key(chunk_x, chunk_z));
}

void Light_System::queue_sunlight_edit(int world_x, int world_y, int world_z) {
    if (owner.m_world_generator && !owner.m_world_generator->get_dimension().has_sky_light) return;
    m_pending_sky_edits.enqueue(world_x, world_y, world_z);
}

void Light_System::process_pending_sky_edits(size_t max_jobs) {
    if (m_pending_sky_edits.active_empty() || max_jobs == 0) return;

    const bool have_player = owner.m_player_chunk.x != std::numeric_limits<int>::min();
    const auto start = std::chrono::steady_clock::now();
    size_t processed = 0;
    constexpr double budget_ms = 2.0;

    // Выбираем среди резидентных X/Z-колонок; спящие правки не сканируются.
    while (processed < max_jobs) {
        const auto next = m_pending_sky_edits.pop_nearest(owner.m_player_chunk.x, owner.m_player_chunk.y, have_player);
        if (!next) break;
        const Pending_Sky_Edit edit = *next;
        const int cx = floor_div_chunk(edit.world_x, Config::chunk_size);
        const int cz = floor_div_chunk(edit.world_z, Config::chunk_size);
        const int lx = edit.world_x - cx * Config::chunk_size;
        const int lz = edit.world_z - cz * Config::chunk_size;
        const uint64_t chunk_column = sunlight_column_key(cx, cz);
        auto height_it = m_sunlight_heightmap.find(chunk_column);
        if (height_it == m_sunlight_heightmap.end() || !height_it->second.top_valid) {
            // Callers warm the old map before changing a block. This fallback handles
            // edits restored by external systems that bypassed that path.
            refresh_sunlight_height_column(cx, cz);
            height_it = m_sunlight_heightmap.find(chunk_column);
        }
        const int old_top = height_it->second.top[static_cast<size_t>(lz) * Config::chunk_size + lx];
        refresh_sunlight_height_cell(cx,cz,lx,lz);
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
            // The expensive relight now runs against a scratch field, with a bounded
            // amount of work per frame.  Only fully propagated results publish.
            auto safe_add=[](int a,int b){return static_cast<int>(std::clamp(int64_t(a)+b,
                int64_t(std::numeric_limits<int>::min())+16,
                int64_t(std::numeric_limits<int>::max())-16));};
            const Cooperative_Local_Sky_Light::Key key{cx, 0, cz};
            m_local_sky_light.enqueue(key,{
                safe_add(edit.world_x,-radius),y0,safe_add(edit.world_z,-radius),
                safe_add(edit.world_x,radius),y1,safe_add(edit.world_z,radius)});
        }

        ++processed;
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= budget_ms) {
            break;
        }
    }
}

void Light_System::process_local_sky_light() {
    OC_ZONE("ChunkMgr::local_sky_light");
    if(m_local_sky_light.empty())return;
    const bool* transparent=Block_Registry::get_instance().sky_transparent_table();
    Light_Dirty_Set dirty;
    Light_Slice_Chunks slice_chunks;
    m_local_sky_light.advance(8192,std::chrono::steady_clock::now()+std::chrono::milliseconds(2),
        [&](int x,int y,int z) -> Cooperative_Local_Sky_Light::Sample {
            if(y<Config::world_min_y||y>Config::world_max_y)return {};
            const Voxel_Cursor c=slice_chunks.at(owner,x,y,z);
            if(!c.chunk)return {};
            const Block_ID id=static_cast<Block_ID>(c.chunk->get_block(c.lx,c.ly,c.lz));
            return {true,transparent[id],c.chunk->get_sky_light(c.lx,c.ly,c.lz)};
        },
        [&](int x,int z){return sunlight_height_at(x,z);},
        [&](int x,int y,int z,uint8_t level) {
            const Voxel_Cursor c=slice_chunks.at(owner,x,y,z);
            if(!c.chunk||c.chunk->get_sky_light(c.lx,c.ly,c.lz)==level)return;
            c.chunk->set_sky_light(c.lx,c.ly,c.lz,level);
            dirty.note(c.cx,c.cy,c.cz,c.lx,c.ly,c.lz);
        });
    for(const glm::ivec3& key:dirty.chunks) {
        note_light_checkpoint(key);
        if(Chunk* c=owner.get_chunk(key.x,key.y,key.z)) {
            c->mark_light_dirty();
            c->compact_light();
        }
    }
    OC_PLOT("Local sky-light jobs pending",m_local_sky_light.pending());
}

void Light_System::recompute_sky_lighting(
    const std::unordered_set<uint64_t>& changed_chunk_columns, int only_chunk_y, bool refresh_heightmap
) {
    OC_ZONE("ChunkMgr::recompute_sky_lighting");
    if (owner.m_world_generator && !owner.m_world_generator->get_dimension().has_sky_light) return;
    // Work on the scheduled layers only. A changed face can invalidate the
    // adjacent layer, but never causes a synchronous world-wide relight.
    if (changed_chunk_columns.empty()) {
        return;
    }

    // Отдельно храним чанки, где свет реально изменился, и чанки, чьи меши читают
    // изменённые граничные значения. Не добавляем все 6/26 соседей для каждого touched chunk.
    std::unordered_set<glm::ivec3, Chunk_Key_Hash> changed_chunks;
    std::unordered_set<glm::ivec3, Chunk_Key_Hash> dirty_chunks;
    auto note_whole_chunk = [&](int cx, int cy, int cz, const std::array<bool, 6>& changed_faces) {
        changed_chunks.insert({cx, cy, cz});
        dirty_chunks.insert({cx, cy, cz});
        for(int face=0;face<6;++face){
            if(!changed_faces[face])continue;
            const auto d=Chunk_Sky_Light::offsets[face];
            const glm::ivec3 p{cx+d.x,cy+d.y,cz+d.z};
            if(!owner.get_chunk(p.x,p.y,p.z))continue;
            dirty_chunks.insert(p);
            // A decrease matters too: the neighbor may have depended on
            // the previous level. Re-solve from direct sources, never add
            // to an old field that may now be too bright.
            m_pending_sky_seams.insert(p);
        }
    };

    for (const uint64_t packed_cc : changed_chunk_columns) {
        const int cx = static_cast<int>(static_cast<int32_t>(packed_cc >> 32));
        const int cz = static_cast<int>(static_cast<int32_t>(packed_cc & 0xFFFFFFFFu));
        m_local_sky_light.residency_changed({
            cx*Config::chunk_size, Config::world_min_y, cz*Config::chunk_size,
            cx*Config::chunk_size+Config::chunk_size-1, Config::world_max_y,
            cz*Config::chunk_size+Config::chunk_size-1});
        const bool sliced=only_chunk_y!=std::numeric_limits<int>::max();
        if(sliced){
            auto* target=owner.get_chunk(cx,only_chunk_y,cz);
            if(!target||keep_resolved_sky_for_direct_pass(*target)){
                // Defer the column reduction until a slice actually needs it.
                if(refresh_heightmap){
                    auto it=m_sunlight_heightmap.find(packed_cc);
                    if(it!=m_sunlight_heightmap.end())it->second.top_valid=false;
                }
                continue;
            }
        }
        if (refresh_heightmap || !m_sunlight_heightmap.contains(packed_cc) ||
            !m_sunlight_heightmap.at(packed_cc).top_valid)
            refresh_sunlight_height_column(cx, cz);
        const Sunlight_Height_Column& height_column = m_sunlight_heightmap.at(packed_cc);

        const int max_top=*std::max_element(height_column.top.begin(),height_column.top.end());
        const int first=sliced?only_chunk_y:Config::world_min_chunk_y;
        const int last=sliced?only_chunk_y:Config::world_max_chunk_y;
        for(int cy=first;cy<=last;++cy){
            Chunk* chunk=owner.get_chunk(cx,cy,cz);
            if(!chunk)continue;
            m_pending_sky_seams.erase({cx,cy,cz});
            if(!sliced && keep_resolved_sky_for_direct_pass(*chunk))continue;
            const int base=cy*Config::chunk_height;
            std::array<bool,6> changed_faces{};
            if(max_top<base){
                if(chunk->set_all_sky_light(15u,changed_faces))note_whole_chunk(cx,cy,cz,changed_faces);
                continue;
            }
            std::array<Chunk*,6> neighbors{};
            for(int face=0;face<6;++face){
                const auto d=Chunk_Sky_Light::offsets[face];
                neighbors[face]=owner.get_chunk(cx+d.x,cy+d.y,cz+d.z);
            }
            if(Chunk_Sky_Light::solve(*chunk,neighbors,Block_Registry::get_instance().sky_transparent_table(),
                                      height_column.top,base,changed_faces))
                note_whole_chunk(cx,cy,cz,changed_faces);
        }
    }

    for (const auto& pos : changed_chunks) {
        note_light_checkpoint(pos);
        if (Chunk* chunk = owner.get_chunk(pos.x, pos.y, pos.z)) chunk->compact_light();
    }
    for (const auto& pos : dirty_chunks) {
        if (Chunk* chunk = owner.get_chunk(pos.x, pos.y, pos.z)) chunk->mark_light_dirty();
    }
}
void Light_System::add_light_source(const glm::ivec3& world_pos,Block_Types type) {
    const bool light=get_block_props(type).light_emission!=0,flame=Torch_Flame::active(type);
    if(!light&&!flame)return;
    const glm::ivec3 key = owner.get_chunk_coords_for_world(world_pos.x, world_pos.y, world_pos.z);
    const uint16_t local_index = light_source_index(
        world_pos.x - key.x * Config::chunk_size,
        world_pos.y - key.y * Config::chunk_height,
        world_pos.z - key.z * Config::chunk_size);
    auto add=[&](auto& table){
        auto& bucket=table[key];
        const auto it=std::lower_bound(bucket.begin(),bucket.end(),local_index);
        if(it==bucket.end()||*it!=local_index)bucket.insert(it,local_index);
    };
    if(light)add(m_light_sources);
    if(flame)add(m_torch_sources);
}

void Light_System::remove_light_source(const glm::ivec3& world_pos,Block_Types type) {
    const bool light=get_block_props(type).light_emission!=0,flame=Torch_Flame::active(type);
    if(!light&&!flame)return;
    const glm::ivec3 key = owner.get_chunk_coords_for_world(world_pos.x, world_pos.y, world_pos.z);
    const uint16_t local_index = light_source_index(
        world_pos.x - key.x * Config::chunk_size,
        world_pos.y - key.y * Config::chunk_height,
        world_pos.z - key.z * Config::chunk_size);
    auto remove=[&](auto& table){
        const auto it=table.find(key);
        if(it==table.end())return;
        auto& bucket=it->second;
        const auto entry=std::lower_bound(bucket.begin(),bucket.end(),local_index);
        if(entry!=bucket.end()&&*entry==local_index)bucket.erase(entry);
        if(bucket.empty())table.erase(it);
    };
    if(light)remove(m_light_sources);
    if(flame)remove(m_torch_sources);
}

void Light_System::queue_local_block_light_edit(int wx,int wy,int wz,int radius) {
    // Integer-safe coordinates for edits near the world coordinate limits.
    auto clamp_add=[](int a,int b) {
        return static_cast<int>(std::clamp(int64_t(a)+b,
            int64_t(std::numeric_limits<int>::min())+16,
            int64_t(std::numeric_limits<int>::max())-16));
    };
    const int y0=std::max(Config::world_min_y,clamp_add(wy,-radius));
    const int y1=std::min(Config::world_max_y,clamp_add(wy,radius));
    if(y0>y1)return;
    const Cooperative_Local_Block_Light::Key key{
        floor_div_chunk(wx,Config::chunk_size),
        floor_div_chunk(wy,Config::chunk_height),
        floor_div_chunk(wz,Config::chunk_size)};
    m_local_block_light.enqueue(key,{
        clamp_add(wx,-radius),y0,clamp_add(wz,-radius),
        clamp_add(wx,radius),y1,clamp_add(wz,radius)});
}

void Light_System::process_local_block_light() {
    OC_ZONE("ChunkMgr::local_block_light");
    if(m_local_block_light.empty())return;
    // An in-progress sample must not publish a result computed against a
    // different resident set. The task re-resolves voxels on restart.
    const bool* transparent=Block_Registry::get_instance().sky_transparent_table();
    const uint8_t* emission=Block_Registry::get_instance().light_emission_table();
    Light_Dirty_Set dirty;
    Light_Slice_Chunks slice_chunks;
    m_local_block_light.advance(8192,std::chrono::steady_clock::now()+std::chrono::milliseconds(2),
        [&](int x,int y,int z) -> Cooperative_Local_Block_Light::Sample {
            if(y<Config::world_min_y||y>Config::world_max_y)return {};
            const Voxel_Cursor c=slice_chunks.at(owner,x,y,z);
            if(!c.chunk)return {};
            const Block_ID id=static_cast<Block_ID>(c.chunk->get_block(c.lx,c.ly,c.lz));
            return {true,transparent[id],emission[id],c.chunk->get_light(c.lx,c.ly,c.lz)};
        },
        [&](int x,int y,int z,uint8_t level) {
            const Voxel_Cursor c=slice_chunks.at(owner,x,y,z);
            if(!c.chunk)return;
            if(c.chunk->get_light(c.lx,c.ly,c.lz)==level)return;
            c.chunk->invalidate_worker_local_light(); // partial destructive relight may precede arrival seed pass
            c.chunk->set_light(c.lx,c.ly,c.lz,level);
            dirty.note(c.cx,c.cy,c.cz,c.lx,c.ly,c.lz);
        });
    for(const glm::ivec3& key:dirty.chunks) {
        note_light_checkpoint(key);
        if(Chunk* c=owner.get_chunk(key.x,key.y,key.z)) {
            c->mark_light_dirty();
            c->compact_light();
        }
    }
    OC_PLOT("Local block-light jobs pending",m_local_block_light.pending());
}
void Light_System::relight_block_light_new_chunks(size_t max_chunks) {
    OC_ZONE("LightSystem::relight_block_light_new_chunks");
    static_assert(Config::chunk_size==32 && Config::chunk_height==32,
                  "row frontier uses the 32-wide chunk layout");
    // A destructive job samples the surrounding light, then publishes in
    // slices. Do not allow the additive arrival wave to mutate that snapshot.
    if (!m_local_block_light.empty()) return;
    if (max_chunks == 0 || (m_chunks_pending_block_light.empty() &&
        !m_block_light_seed_progress && m_block_light_frontier.empty())) return;

    // All work stays on the world owner thread. Seeds and BFS are both resumable:
    // a large lava sea or a long propagation frontier cannot consume an entire frame.
    const auto start = std::chrono::steady_clock::now();
    const auto deadline = start + std::chrono::milliseconds(2);
    const auto seed_deadline = start + std::chrono::milliseconds(1);
    constexpr size_t max_seed_operations = 4096;
    constexpr size_t max_bfs_nodes = 8192;
    size_t seed_operations = 0;
    size_t completed_chunks = 0;
    Light_Dirty_Set dirty;
    const uint8_t* emission = Block_Registry::get_instance().light_emission_table();
    const bool* transparent = Block_Registry::get_instance().sky_transparent_table();
    static constexpr glm::ivec3 faces[6] = {
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
    };

    auto push = [&](const Voxel_Cursor& cursor, uint8_t level) {
        m_block_light_frontier.push({cursor.cx, cursor.cy, cursor.cz,
            light_source_index(cursor.lx, cursor.ly, cursor.lz), level});
    };
    const auto time_up = [&]() {
        return seed_operations >= max_seed_operations ||
            ((seed_operations & 63u) == 0 && std::chrono::steady_clock::now() >= seed_deadline);
    };

    while (completed_chunks < max_chunks) {
        if (!m_block_light_seed_progress) {
            if (m_chunks_pending_block_light.empty()) break;
            m_block_light_seed_progress.emplace();
            m_block_light_seed_progress->chunk = m_chunks_pending_block_light.front();
            m_chunks_pending_block_light.pop_front();
        }
        auto& progress = *m_block_light_seed_progress;
        const glm::ivec3 pos = progress.chunk;
        Chunk* chunk = owner.get_chunk(pos.x, pos.y, pos.z);
        if (!chunk) {
            m_block_light_seed_progress.reset();
            ++completed_chunks;
            continue;
        }

        if(!progress.sources_done && progress.source_cursor==0 && chunk->take_worker_local_light_ready())
            progress.sources_done=true; // already an exact local fixed point; faces still reconcile
        if (!progress.sources_done) {
            const auto it = m_light_sources.find(pos);
            const size_t count = it == m_light_sources.end() ? 0 : it->second.size();
            while (progress.source_cursor < count) {
                const uint16_t source = it->second[progress.source_cursor++];
                const glm::ivec3 local = light_source_local(source);
                const uint8_t level = emission[static_cast<Block_ID>(
                    chunk->get_block(local.x, local.y, local.z))];
                if (level) {
                    if (chunk->get_light(local.x, local.y, local.z) < level) {
                        chunk->set_light(local.x, local.y, local.z, level);
                        dirty.note(pos.x, pos.y, pos.z, local.x, local.y, local.z);
                    }
                    if (level > 1u) {
                        const Voxel_Cursor c{pos.x, pos.y, pos.z, local.x, local.y, local.z, chunk};
                        for (int side = 0; side < 6; ++side) {
                            const Voxel_Cursor nb = step_cursor(c, k_dx6[side], k_dy6[side], k_dz6[side], owner);
                            if (!nb.chunk) continue;
                            const Block_ID id = static_cast<Block_ID>(
                                nb.chunk->get_block(nb.lx, nb.ly, nb.lz));
                            if (transparent[id] && nb.chunk->get_light(nb.lx, nb.ly, nb.lz) < level - 1u) {
                                push(c, level);
                                break;
                            }
                        }
                    }
                }
                ++seed_operations;
                if (time_up()) break;
            }
            if (progress.source_cursor < count) break;
            progress.sources_done = true;
        }

        while (progress.face < 6) {
            const glm::ivec3 delta = faces[progress.face];
            Chunk* neighbor = owner.get_chunk(pos.x + delta.x, pos.y + delta.y, pos.z + delta.z);
            if (!neighbor) {
                ++progress.face;
                progress.face_cursor = 0;
                continue;
            }
            const int constant_a=chunk->constant_block_level(),constant_b=neighbor->constant_block_level();
            if(constant_a>=0&&constant_b>=0&&std::abs(constant_a-constant_b)<=1){
                ++progress.face;progress.face_cursor=0;continue;
            }
            const unsigned axis = progress.face / 2u;
            const unsigned side = (progress.face & 1u) ? 31u : 0u;
            const size_t stride = axis == 0 ? 1u : axis == 1 ? 1024u : 32u;
            // Y/Z seams are contiguous X rows on both sides. Scan an entire
            // row in one SIMD-friendly batch; X seams are strided and retain
            // the sparse pair scan below. Face cursor advances only after a
            // whole row, and no snapshot persists across slices.
            if(axis!=0){
                while(progress.face_cursor<1024 && seed_operations+32<=max_seed_operations){
                    if(std::chrono::steady_clock::now()>=seed_deadline)break;
                    const int r=int(progress.face_cursor/32);
                    const int ay=axis==1?int(side):r,az=axis==2?int(side):r;
                    const int by=axis==1?31-int(side):r,bz=axis==2?31-int(side):r;
                    std::array<Block_ID,32> ai,bi;
                    std::array<uint8_t,32> al,bl,at,bt,ab,ba;
                    chunk->read_light_row(ay,az,ai.data(),al.data());
                    neighbor->read_light_row(by,bz,bi.data(),bl.data());
                    for(size_t i=0;i<32;++i){at[i]=uint8_t(transparent[ai[i]]);bt[i]=uint8_t(transparent[bi[i]]);}
                    Light_DOD::face_candidates(ab.data(),ba.data(),al.data(),bl.data(),at.data(),bt.data(),32);
                    std::array<uint32_t,16> from_a{},from_b{};
                    unsigned levels_a=0,levels_b=0;
                    for(unsigned x=0;x<32;++x){
                        if(ab[x]){from_a[al[x]]|=1u<<x;levels_a|=1u<<al[x];}
                        if(ba[x]){from_b[bl[x]]|=1u<<x;levels_b|=1u<<bl[x];}
                    }
                    while(levels_a){const unsigned l=std::countr_zero(levels_a);levels_a&=levels_a-1;
                        m_block_light_frontier.push_row({pos.x,pos.y,pos.z,uint16_t(ay*32+az),uint8_t(l)},from_a[l]);}
                    while(levels_b){const unsigned l=std::countr_zero(levels_b);levels_b&=levels_b-1;
                        m_block_light_frontier.push_row({pos.x+delta.x,pos.y+delta.y,pos.z+delta.z,uint16_t(by*32+bz),uint8_t(l)},from_b[l]);}
                    progress.face_cursor+=32;seed_operations+=32;
                }
                if(progress.face_cursor<1024)break;
                progress.face_cursor=0;++progress.face;continue;
            }
            while (progress.face_cursor < 1024) {
                const size_t a = progress.face_cursor / 32u;
                const size_t b = progress.face_cursor % 32u;
                const size_t x = axis == 0 ? side : a;
                const size_t y = axis == 1 ? side : (axis == 0 ? a : b);
                const size_t z = axis == 2 ? side : b;
                const size_t i = y * 1024u + z * 32u + x;
                const size_t j = (progress.face & 1u) ? i - 31u * stride : i + 31u * stride;
                const int ax = static_cast<int>(i & 31u);
                const int ay = static_cast<int>(i >> 10u);
                const int az = static_cast<int>((i >> 5u) & 31u);
                const int bx = static_cast<int>(j & 31u);
                const int by = static_cast<int>(j >> 10u);
                const int bz = static_cast<int>((j >> 5u) & 31u);
                const uint8_t la = chunk->get_light(ax, ay, az);
                const uint8_t lb = neighbor->get_light(bx, by, bz);
                if (Generation_Light_Propagation::can_cross(la, lb) &&
                    transparent[static_cast<Block_ID>(neighbor->get_block(bx, by, bz))]) {
                    push(Voxel_Cursor{pos.x, pos.y, pos.z, ax, ay, az, chunk}, la);
                }
                if (Generation_Light_Propagation::can_cross(lb, la) &&
                    transparent[static_cast<Block_ID>(chunk->get_block(ax, ay, az))]) {
                    push(Voxel_Cursor{pos.x + delta.x, pos.y + delta.y, pos.z + delta.z,
                                      bx, by, bz, neighbor}, lb);
                }
                ++progress.face_cursor;
                ++seed_operations;
                if (time_up()) break;
            }
            if (progress.face_cursor < 1024) break;
            progress.face_cursor = 0;
            ++progress.face;
        }
        if (progress.face < 6) break;
        m_block_light_seed_progress.reset();
        ++completed_chunks;
        if (time_up()) break;
    }

    // No pointer to a Chunk survives a call. Any evicted chunk is re-resolved
    // and skipped. Reloading a chunk schedules a fresh seed pass on arrival.
    m_block_light_frontier.drain(max_bfs_nodes, deadline,
        [&](const Light_Row_Frontier::Key& row, uint32_t mask, auto&& enqueue) {
            Chunk* chunk = owner.get_chunk(row.cx, row.cy, row.cz);
            if (!chunk) return;
            const int y=row.row/32, z=row.row%32;
            // Validate queued lanes against the live field. A stronger light
            // may have arrived since enqueue; a weakened lane is stale.
            std::array<uint32_t,16> active{};
            unsigned active_levels=0;
            while(mask){
                const int x=std::countr_zero(mask);mask&=mask-1;
                const uint8_t actual=chunk->get_light(x,y,z);
                if(actual>=row.level&&actual>1){active[actual]|=uint32_t{1}<<x;active_levels|=1u<<actual;}
            }
            auto spread_row=[&](Chunk* target,int cx,int cy,int cz,int ty,int tz,
                                uint32_t candidates,uint8_t level){
                if(!target||!candidates)return;
                uint32_t changed=0;
                // The sparse path avoids decoding a whole row for a single
                // light ray. Dense rows use a contiguous SIMD compare kernel.
                if(std::popcount(candidates)>=12){
                    std::array<Block_ID,32> ids;
                    std::array<uint8_t,32> old,optical,accepted;
                    target->read_light_row(ty,tz,ids.data(),old.data());
                    for(size_t i=0;i<32;++i)optical[i]=uint8_t(transparent[ids[i]]);
                    Light_DOD::block_row_candidates(accepted.data(),old.data(),optical.data(),level,32);
                    while(candidates){
                        const int x=std::countr_zero(candidates);
                        const uint32_t bit=uint32_t{1}<<x;candidates^=bit;
                        if(!accepted[x])continue;
                        target->set_light(x,ty,tz,level);changed|=bit;
                        dirty.note(cx,cy,cz,x,ty,tz);
                    }
                }else while(candidates){
                    const int x=std::countr_zero(candidates);
                    const uint32_t bit=uint32_t{1}<<x;candidates^=bit;
                    const Block_ID id=static_cast<Block_ID>(target->get_block(x,ty,tz));
                    if(!transparent[id]||target->get_light(x,ty,tz)>=level)continue;
                    target->set_light(x,ty,tz,level);changed|=bit;
                    dirty.note(cx,cy,cz,x,ty,tz);
                }
                enqueue({cx,cy,cz,uint16_t(ty*32+tz),level},changed);
            };
            // The X-row bit shifts represent the two horizontal edges in a
            // single word. Y/Z edges copy the word into adjacent rows. X
            // boundary bits are explicitly carried to the neighbouring chunk.
            while(active_levels){
                const int actual=int(std::bit_width(active_levels))-1;
                active_levels^=1u<<actual;
                const uint32_t bits=active[actual];
                auto source=row;source.level=uint8_t(actual);
                Light_Row_Frontier::spread<false>(source,bits,[&](const auto& dest,uint32_t candidates){
                    Chunk* target=dest.cx==row.cx&&dest.cy==row.cy&&dest.cz==row.cz
                        ?chunk:owner.get_chunk(dest.cx,dest.cy,dest.cz);
                    spread_row(target,dest.cx,dest.cy,dest.cz,dest.row/32,dest.row%32,candidates,dest.level);
                });
            }
        });

    for (const glm::ivec3& key : dirty.chunks) {
        note_light_checkpoint(key);
        if (Chunk* chunk = owner.get_chunk(key.x, key.y, key.z)) {
            chunk->mark_light_dirty();
            chunk->compact_light();
        }
    }
}
// Frame-local visual point lights. This lookup is intentionally read-only and
// does not mutate the block-light BFS or mesh rebuild queues.
std::vector<Light_System::Visual_Block_Light> Light_System::collect_visual_block_lights(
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
                const Chunk* chunk=std::as_const(owner).get_chunk(cx,cy,cz);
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

std::vector<Torch_Flame::Emitter> Light_System::collect_torch_flames(glm::vec3 eye) const {
    if(m_torch_sources.empty())return {};
    constexpr float radius=18.f;
    constexpr size_t budget=32;
    struct Candidate { float distance; Torch_Flame::Emitter value; };
    std::array<Candidate,budget> near{};
    size_t count=0;
    const auto lo=owner.get_chunk_coords_for_world(int(std::floor(eye.x-radius)),
        int(std::floor(eye.y-radius)),int(std::floor(eye.z-radius)));
    const auto hi=owner.get_chunk_coords_for_world(int(std::floor(eye.x+radius)),
        int(std::floor(eye.y+radius)),int(std::floor(eye.z+radius)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        const auto it=m_torch_sources.find({x,y,z});
        if(it==m_torch_sources.end())continue;
        const Chunk* chunk=std::as_const(owner).get_chunk(x,y,z);
        if(!chunk)continue;
        const glm::ivec3 origin{x*Config::chunk_size,y*Config::chunk_height,z*Config::chunk_size};
        const auto& indices=it->second;
        // More than 256 flames in the same chunk is a stress case; decimate
        // deterministically instead of scanning the whole bucket each tick.
        const size_t stride=std::max<size_t>(1,(indices.size()+255)/256);
        for(size_t i=0;i<indices.size();i+=stride){
            const auto local=light_source_local(indices[i]);
            const glm::ivec3 p=origin+local;
            const glm::vec3 delta=glm::vec3(p)+glm::vec3(.5f)-eye;
            const float d=glm::dot(delta,delta);
            if(d>radius*radius||(count==budget&&d>=near.back().distance))continue;
            const auto type=chunk->get_block(local.x,local.y,local.z);
            if(!Torch_Flame::active(type))continue; // deferred journal or switched off
            const auto end=near.begin()+count;
            auto pos=std::lower_bound(near.begin(),end,d,
                [](const Candidate& a,float next){return a.distance<next;});
            std::move_backward(pos,count==budget?end-1:end,count==budget?end:end+1);
            *pos={d,{p,chunk->get_meta(local.x,local.y,local.z),type==Block_Types::Signal_Clamp}};
            count=std::min(budget,count+1);
        }
    }
    std::vector<Torch_Flame::Emitter> result;
    result.reserve(count);
    for(size_t i=0;i<count;++i)result.push_back(near[i].value);
    return result;
}

void Light_System::advance_sky_seams(size_t limit,std::chrono::steady_clock::time_point deadline){
    OC_ZONE("LightSystem::sky seams");
    for(size_t i=0;i<limit && !m_pending_sky_seams.empty();++i){
        if(std::chrono::steady_clock::now()>=deadline)break;
        const auto p=*m_pending_sky_seams.begin();
        m_pending_sky_seams.erase(m_pending_sky_seams.begin());
        recompute_sky_lighting({sunlight_column_key(p.x,p.z)},p.y,false);
    }
}

void Light_System::trace_work_state()noexcept{
    const auto state=work_state();
    if(state.has_dormant()!=m_trace_dormant){
        m_trace_dormant=state.has_dormant();
        Mesh_Trace::event("org_light_dormant",owner.m_chunk_lookup_identity,m_trace_dormant);
    }
    const auto mask=state.active_mask();
    if(mask==m_trace_wave_mask)return;
    const auto now=Checkpoint_Clock::now();
    if(!m_trace_wave_mask){
        if(++m_trace_wave_sequence==0)++m_trace_wave_sequence;
        m_trace_wave_start=now;
        Mesh_Trace::event("org_light_wave_open",owner.m_chunk_lookup_identity,m_trace_wave_sequence,mask);
    }else if(state.stable()){
        const auto us=std::chrono::duration_cast<std::chrono::microseconds>(now-m_trace_wave_start).count();
        Mesh_Trace::event("org_light_wave_settled",owner.m_chunk_lookup_identity,m_trace_wave_sequence,us);
    }else{
        Mesh_Trace::event("org_light_wave_state",owner.m_chunk_lookup_identity,m_trace_wave_sequence,mask,
            std::chrono::duration_cast<std::chrono::microseconds>(now-m_trace_wave_start).count());
    }
    m_trace_wave_mask=mask;
}

void Light_System::advance(std::chrono::steady_clock::time_point chunk_apply_start) {
    OC_ZONE("LightSystem::advance");
    const bool trace=Mesh_Trace::on();
    if(trace)trace_work_state();
    struct WaveTraceEnd{Light_System* self;~WaveTraceEnd(){if(self)self->trace_work_state();}};
    WaveTraceEnd waveEnd{trace?this:nullptr};
    process_local_block_light();
    if (owner.capture_active()) return;

    // Nether and End have no sky lighting. Block light still needs its own
    // incremental propagation and must not be disabled here.
    if (owner.m_world_generator && !owner.m_world_generator->get_dimension().has_sky_light) {
        m_columns_pending_sky_recompute.clear();
        m_pending_sky_seams.clear();
        m_sky_column_slices.clear();
        m_pending_sky_edits.clear();
        m_local_sky_light.clear();
        relight_block_light_new_chunks(8);
        return;
    }

    // User edits use a local, deferred relight job. It is separate from the full-column
    // direct-sun pass used when a chunk streams in, so a block edit never forces every
    // vertical chunk in its 32x32 column to rebuild its mesh.
    if (!m_pending_sky_edits.active_empty()) process_pending_sky_edits(1);
    process_local_sky_light();

    const auto sky_start = std::chrono::steady_clock::now();
    constexpr auto sky_budget = std::chrono::milliseconds(2);
    advance_sky_seams(2,sky_start+sky_budget);
    // Keep block-light propagation progressing even on frames where no new sky column was added.
    if (m_columns_pending_sky_recompute.empty() && !m_sky_column_slices.active()) {
        relight_block_light_new_chunks(8);
        return;
    }

    // A previously selected column continues from its next vertical chunk.
    // One complete vertical chunk is the atomic unit: no saved Chunk* or half-
    // updated chunk survives between calls, and re-arrivals reschedule the column.
    constexpr double sky_defer_after_ms = 2.0;
    constexpr int sky_max_defer_frames = 2;
    if (!m_sky_column_slices.active()) {
        const bool have_player = owner.m_player_chunk.x != std::numeric_limits<int>::min();
        uint64_t closest_key = 0;
        int64_t closest_score = std::numeric_limits<int64_t>::max();
        bool found = false;
        for (const uint64_t key : m_columns_pending_sky_recompute) {
            const int cx = static_cast<int>(static_cast<int32_t>(key >> 32));
            const int cz = static_cast<int>(static_cast<int32_t>(key & 0xFFFFFFFFu));
            const int64_t dx = static_cast<int64_t>(cx) - owner.m_player_chunk.x;
            const int64_t dz = static_cast<int64_t>(cz) - owner.m_player_chunk.y;
            const int64_t score = have_player ? dx * dx + dz * dz : 0;
            if (!found || score < closest_score || (score == closest_score && key < closest_key)) {
                found = true;
                closest_score = score;
                closest_key = key;
            }
        }
        if (!found) { relight_block_light_new_chunks(8); return; }
        if (m_sky_defer_frames < sky_max_defer_frames &&
            std::chrono::duration<double, std::milli>(sky_start - chunk_apply_start).count() >= sky_defer_after_ms) {
            ++m_sky_defer_frames;
            relight_block_light_new_chunks(8);
            return;
        }
        m_columns_pending_sky_recompute.erase(closest_key);
        m_sky_column_slices.start(closest_key);
    }
    const auto completed = m_sky_column_slices.advance(2, sky_start + sky_budget,
        [&](uint64_t key, int cy) {
            const int cx = static_cast<int>(static_cast<int32_t>(key >> 32));
            const int cz = static_cast<int>(static_cast<int32_t>(key & 0xFFFFFFFFu));
            return owner.get_chunk(cx,cy,cz) != nullptr;
        },
        [&](uint64_t key, int cy, bool first) {
            recompute_sky_lighting(std::unordered_set<uint64_t>{key}, cy, first);
        });
    m_frames_since_sky_recompute = 0;
    if (completed) m_sky_defer_frames = 0;
    relight_block_light_new_chunks(8);
}

Light_Save_Certificate::Snapshot_Ptr Light_System::capture_save_light(const Chunk& chunk,bool include_halo) const {
    namespace C=Light_Save_Certificate;
    try {
        // Immediate block save is intentionally cheap: the field can still
        // be in flight. The post-propagation checkpoint owns halo capture.
        if(!include_halo){
            if(chunk.get_blocks().initial_sky_cache())return {};
            const auto& registry=Block_Registry::get_instance();
            if(!chunk.get_blocks().any_used_block([&](Block_ID id){return id<registry.id_capacity()&&registry.light_emission_table()[id]!=0;}))return {};
            auto snapshot=std::make_shared<C::Snapshot>();
            snapshot->target=chunk.get_light_grid();
            return snapshot;
        }
        if(!m_save_halo.expired())return {};
        const C::Position center{chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()};
        if(!Resolved_Sky_Proof::valid(center))return {};
        std::array<C::Position,Resolved_Light_Proof::D::count> neighbours;
        if(!Resolved_Light_Proof::D::neighbours(center,neighbours))return {};
        std::array<const Chunk*,Resolved_Light_Proof::count> chunks{};
        chunks[0]=&chunk;
        for(size_t i=1;i<chunks.size();++i){
            const auto p=neighbours[i-1];chunks[i]=owner.get_chunk(p[0],p[1],p[2]);
            if(!chunks[i]&&(owner.m_chunks.contains(p[0],p[1],p[2])||
               owner.m_gpu_chunk_claims.contains({p[0],p[1],p[2]})))return {};
        }
        // One bounded capture, no solver or disk operations on the owner.
        auto halo=std::make_shared<C::Halo>();halo->center=center;
        for(size_t i=0;i<chunks.size();++i){
            if(!chunks[i]){halo->absent|=1u<<i;continue;}
            halo->layers[i].blocks=chunks[i]->get_blocks();
            halo->layers[i].light=chunks[i]->get_light_grid();
        }
        if(owner.m_world_generator&&owner.m_world_generator->get_dimension().has_sky_light){
            const size_t upper=size_t(std::max(0,Config::world_max_chunk_y-center[1]-1))*9;
            halo->upper_roofs.reserve(upper);
            for(size_t i=0;i<upper;++i){
                const auto p=Resolved_Sky_Proof::key_at(center,i);
                if(const auto* c=owner.get_chunk(p[0],p[1],p[2])){
                    if(!c->optical_digest())break;
                    halo->upper_roofs.push_back({c->opaque_tops(),*c->optical_digest()});
                    continue;
                }
                if(owner.m_chunks.contains(p[0],p[1],p[2])||
                   owner.m_gpu_chunk_claims.contains({p[0],p[1],p[2]}))break;
                const auto it=m_sunlight_heightmap.find(sunlight_column_key(p[0],p[2]));
                if(it!=m_sunlight_heightmap.end()){
                    const auto& history=it->second.evicted_roofs;
                    if(const auto* roof=history.find(p[1])){
                        const auto digest=history.optics(p[1]);if(!digest)break;
                        halo->upper_roofs.push_back({*roof,*digest});continue;
                    }
                }
                // The writer checks the hypothesis against the durable index.
                halo->upper_roofs.push_back({{},Resolved_Light_Proof::no_record});
            }
            halo->sky_complete=halo->upper_roofs.size()==upper;
            if(!halo->sky_complete)halo->upper_roofs.clear();
        }
        auto snapshot=std::make_shared<C::Snapshot>();
        // The checkpoint reads the halo, not a second copy of the target.
        snapshot->halo=halo;m_save_halo=halo;
        return snapshot;
    }catch(const std::bad_alloc&){return {};}
}

void Light_System::queue_light_checkpoint(glm::ivec3 position,Checkpoint_Clock::time_point ready,uint8_t attempts) noexcept {
    // Dirty events re-arm a fresh budget. A stalled optional cache cannot
    // monopolize a tick or keep copying the same neighbourhood indefinitely.
    constexpr size_t max_pending=2048;
    if(position.y<Config::world_min_chunk_y||position.y>Config::world_max_chunk_y||attempts>=4)return;
    auto& queue=m_light_checkpoint_queue;
    auto& pending=m_light_checkpoint_pending;
    if(auto it=pending.find(position);it!=pending.end()){
        if(!attempts){it->second->ready=ready;it->second->attempts=0;}
        return;
    }
    if(queue.size()>=max_pending&&attempts)return;
    try{
        queue.push_back({position,ready,attempts});
        try{pending.emplace(position,std::prev(queue.end()));}
        catch(...){queue.pop_back();return;}
        if(queue.size()>max_pending){
            pending.erase(queue.front().key);queue.pop_front();
        }
    }catch(...){}
}
void Light_System::note_light_checkpoint(glm::ivec3 position) noexcept {
    queue_light_checkpoint(position,Checkpoint_Clock::time_point{});
}
bool Light_System::checkpoint_before_unload(const Chunk& chunk,bool queued) noexcept {
    const glm::ivec3 key{chunk.get_chunk_x(),chunk.get_chunk_y(),chunk.get_chunk_z()};
    if(!queued&&!chunk.needs_work_snapshot()&&!m_light_checkpoint_pending.contains(key))return false;
    if(m_light_checkpoint_inflight||!m_save_halo.expired())return false;
    try{
        const auto& region=owner.m_gpu_persistence_region;
        if(!region)return false;
        auto snapshot=capture_save_light(chunk,true);
        if(!snapshot||!snapshot->halo)return false;
        auto receipt=std::make_shared<Light_Save_Certificate::Receipt>();
        if(!owner.m_chunk_io->enqueue_light_checkpoint(region,std::move(snapshot),receipt))return false;
        const bool sky=owner.m_world_generator&&owner.m_world_generator->get_dimension().has_sky_light;
        m_light_checkpoint_inflight=Checkpoint_In_Flight{key,uint8_t(Light_Save_Certificate::block_saved|
            (sky?Light_Save_Certificate::sky_saved:0)),std::move(receipt),0,
            chunk.get_instance_id(),chunk.get_blocks_version(),chunk.get_dirty_epoch()};
        if(Mesh_Trace::on())Mesh_Trace::point("org_light_checkpoint_begin",key,
            chunk.get_instance_id(),chunk.get_blocks_version(),chunk.get_dirty_epoch());
        return true;
    }catch(...){return false;}
}
Light_Local_Readiness::Pair Light_System::checkpoint_readiness(glm::ivec3 p)const noexcept{
    using L=Light_Local_Readiness::State;
    using namespace Light_Local_Readiness;
    const auto global=work_state();
    if(global.stable())return {};
    constexpr int guard=1,reach=2,side=Config::chunk_size;
    static_assert(Config::chunk_height==side);
    const auto lo=[](int x){return (int64_t(x)-guard)*side;};
    const auto hi=[](int x){return (int64_t(x)+guard+1)*side-1;};
    const int64_t x0=lo(p.x),y0=lo(p.y),z0=lo(p.z),x1=hi(p.x),y1=hi(p.y),z1=hi(p.z);
    if(std::min({x0,y0,z0})<INT32_MIN||std::max({x1,y1,z1})>INT32_MAX)return {L::Unknown,L::Unknown};
    size_t budget=64;
    Pair result;
    const auto near3=[&](glm::ivec3 k){return near(k.x,p.x,reach)&&near(k.y,p.y,reach)&&near(k.z,p.z,reach);};
    const auto near2=[&](glm::ivec3 k){return near(k.x,p.x,reach)&&near(k.z,p.z,reach);};
    if(global.block_pending()){
        result.block=bounded(m_chunks_pending_block_light,budget,near3);
        if(m_block_light_seed_progress&&near3(m_block_light_seed_progress->chunk))result.block=L::Pending;
        if(result.block!=L::Pending)result.block=merge(result.block,m_block_light_frontier.readiness(budget,
            [&](const auto& k){return near(k.cx,p.x,reach)&&near(k.cy,p.y,reach)&&near(k.cz,p.z,reach);}));
        if(result.block!=L::Pending)result.block=merge(result.block,m_local_block_light.readiness(
            {int(x0),int(y0),int(z0),int(x1),int(y1),int(z1)},budget));
        if(result.block!=L::Pending)result.block=merge(result.block,bounded(m_fluid_light_regions,budget,[&](const auto& item){
            const auto& k=item.first;const int64_t r=int64_t(item.second)+3;
            const int64_t x=int64_t(k.x)*4+2,y=int64_t(k.y)*4+2,z=int64_t(k.z)*4+2;
            return x-r<=x1&&x+r>=x0&&y-r<=y1&&y+r>=y0&&z-r<=z1&&z+r>=z0;
        }));
        if(!m_fluid_light_queue.empty()&&m_fluid_light_regions.empty())result.block=merge(result.block,L::Unknown);
    }
    if(global.sky_pending()){
        // Column tasks have an unbounded vertical direct-sun dependency, but
        // horizontal propagation falls by at least one per voxel.
        for(int dz=-reach;dz<=reach;++dz)for(int dx=-reach;dx<=reach;++dx){
            const int x=p.x+dx,z=p.z+dz;
            const auto key=sunlight_column_key(x,z);
            if(m_columns_pending_sky_recompute.contains(key)||m_sky_column_slices.active_key()==key||
               m_pending_sky_edits.active_contains(x,z))result.sky=L::Pending;
        }
        if(result.sky!=L::Pending)result.sky=merge(result.sky,bounded(m_pending_sky_seams,budget,near2));
        if(result.sky!=L::Pending)result.sky=merge(result.sky,m_local_sky_light.readiness(
            {int(x0),int(y0),int(z0),int(x1),int(y1),int(z1)},budget));
    }
    return result;
}

void Light_System::advance_light_checkpoints(std::chrono::steady_clock::time_point start){
    using namespace std::chrono;
    const auto now=Checkpoint_Clock::now();
    // A queued request is not a persisted field. Only the IO receipt can
    // retire it; transient failures and incomplete certificates back off.
    if(m_light_checkpoint_inflight){
        const auto& request=*m_light_checkpoint_inflight;
        const auto saved=request.receipt->channels.load(std::memory_order_acquire);
        if(saved==Light_Save_Certificate::pending)return;
        const auto* c=owner.get_chunk(request.key.x,request.key.y,request.key.z);
        const bool same=c&&c->get_instance_id()==request.instance&&
            c->get_blocks_version()==request.blocks&&c->get_dirty_epoch()==request.dirty;
        if(Mesh_Trace::on())Mesh_Trace::point("org_light_checkpoint_receipt",request.key,saved,request.required,same);
        // The durable proof describes its immutable halo snapshot. An edit
        // or reload while IO was in flight must not credit that old receipt
        // as readiness of the current local revision. A later dirty event
        // usually already queued it; explicitly re-arm if it did not.
        if(c&&!same)queue_light_checkpoint(request.key,now);
        else if(c&&(saved&request.required)!=request.required)
            queue_light_checkpoint(request.key,now+seconds(1<<request.attempts),request.attempts+1);
        m_light_checkpoint_inflight.reset();
    }
    if(owner.capture_active()||!m_save_halo.expired())return;
    // No global-idle requirement: the immutable certificate checks the
    // actual local fixed point. Streaming elsewhere cannot starve saves.
    // Do at most four cheap probes and one expensive capture per tick.
    const auto attempts=std::min<size_t>(4,m_light_checkpoint_queue.size());
    for(size_t i=0;i<attempts;++i){
        if(Checkpoint_Clock::now()-start>=milliseconds(2))return;
        auto& queue=m_light_checkpoint_queue;
        const auto request=queue.front();
        const auto p=request.key;
        if(request.ready>now){queue.splice(queue.end(),queue,queue.begin());continue;}
        m_light_checkpoint_pending.erase(p);queue.pop_front();
        const auto* c=owner.get_chunk(p.x,p.y,p.z);
        if(!c)continue;
        const auto ready=checkpoint_readiness(p);
        if(Mesh_Trace::on())Mesh_Trace::point("org_light_local_ready",p,
            int(ready.block)|(int(ready.sky)<<2),c->get_instance_id(),c->get_dirty_epoch());
        const bool sky=owner.m_world_generator&&owner.m_world_generator->get_dimension().has_sky_light;
        if(Light_Local_Readiness::postpone(ready,sky)){
            // The result is not a failed certificate, merely unfinished local
            // propagation. Unknown still takes the exact writer-proof path.
            queue_light_checkpoint(p,now+milliseconds(50),request.attempts);
            continue;
        }
        const auto before=m_save_halo;
        if(!checkpoint_before_unload(*c,true)){
            queue_light_checkpoint(p,now+milliseconds(250<<request.attempts),request.attempts+1);
            // A rejected IO enqueue releases its snapshot immediately. The
            // weak owner still identifies a completed copy, even after expiry.
            if(before.owner_before(m_save_halo)||m_save_halo.owner_before(before))return;
            continue;
        }
        m_light_checkpoint_inflight->attempts=request.attempts;
        return;
    }
}

void Light_System::clear() {
    if(m_trace_wave_mask&&Mesh_Trace::on())Mesh_Trace::event("org_light_wave_cancelled",owner.m_chunk_lookup_identity,m_trace_wave_sequence,m_trace_wave_mask);
    m_trace_wave_mask=0;m_trace_dormant=false;
    m_light_sources.clear(); m_torch_sources.clear(); m_chunks_pending_block_light.clear();
    m_light_checkpoint_queue.clear();m_light_checkpoint_pending.clear();m_light_checkpoint_inflight.reset();
    m_block_light_seed_progress.reset(); m_block_light_frontier.clear();
    m_local_block_light.clear(); m_local_sky_light.clear();
    m_fluid_light_regions.clear(); m_fluid_light_queue.clear();
    m_columns_pending_sky_recompute.clear(); m_sky_column_slices.clear(); m_pending_sky_seams.clear();
    m_pending_sky_edits.clear(); m_sunlight_heightmap.clear();
    m_frames_since_sky_recompute=0; m_sky_defer_frames=0;
}
void Light_System::remember_evicted_roof(int cx,int cy,int cz) {
    if(!owner.m_world_generator||!owner.m_world_generator->get_dimension().has_sky_light)return;
    if(const auto* chunk=owner.get_chunk(cx,cy,cz)){
        auto& column=m_sunlight_heightmap.try_emplace(sunlight_column_key(cx,cz)).first->second;
        column.evicted_roofs.remember(cy,chunk->opaque_tops(),chunk->optical_digest());
    }
}
void Light_System::discard_evicted_roof(int cx,int cy,int cz) {
    const auto it=m_sunlight_heightmap.find(sunlight_column_key(cx,cz));
    if(it==m_sunlight_heightmap.end()||!it->second.evicted_roofs.find(cy))return;
    // Schedule before removing the summary, so a failed allocation leaves
    // the previous state intact. Called before granting foreign authority.
    queue_sunlight_rebuild(cx,cz);
    it->second.evicted_roofs.forget(cy);
    it->second.top_valid=false;
}
void Light_System::prepare_unload(int cx,int cy,int cz,bool column_still_loaded) {
            m_local_sky_light.residency_changed({
                cx*Config::chunk_size,cy*Config::chunk_height,cz*Config::chunk_size,
                cx*Config::chunk_size+Config::chunk_size-1,
                cy*Config::chunk_height+Config::chunk_height-1,
                cz*Config::chunk_size+Config::chunk_size-1});
            m_local_block_light.residency_changed({
                cx*Config::chunk_size,cy*Config::chunk_height,cz*Config::chunk_size,
                cx*Config::chunk_size+Config::chunk_size-1,
                cy*Config::chunk_height+Config::chunk_height-1,
                cz*Config::chunk_size+Config::chunk_size-1});
            if (column_still_loaded) remember_evicted_roof(cx,cy,cz);
            // Eviction does not change the roof of a still-resident column.
            // Existing pending jobs remain queued; do not add a full pass.
}
void Light_System::commit_unload(int cx,int cy,int cz,bool column_still_loaded) {
        m_pending_sky_seams.erase({cx,cy,cz});
        m_light_sources.erase({cx, cy, cz});
        m_torch_sources.erase({cx, cy, cz});
        if (!column_still_loaded) {
            m_pending_sky_edits.set_column_resident(cx, cz, false);
            const uint64_t column_key = (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) |
                                        static_cast<uint32_t>(cz);
            m_sunlight_heightmap.erase(column_key);
        }
}
void Light_System::arrival_invalidate(glm::ivec3 p,bool sky) {
    const int x=p.x*Config::chunk_size,y=p.y*Config::chunk_height,z=p.z*Config::chunk_size;
    const int x1=x+Config::chunk_size-1,y1=y+Config::chunk_height-1,z1=z+Config::chunk_size-1;
    if(sky)m_local_sky_light.residency_changed({x,y,z,x1,y1,z1});
    else m_local_block_light.residency_changed({x,y,z,x1,y1,z1});
}
void Light_System::arrival_column(glm::ivec3 p) {
    m_pending_sky_edits.set_column_resident(p.x,p.z,true);
    queue_sunlight_rebuild(p.x,p.z);
    if(auto it=m_sunlight_heightmap.find(sunlight_column_key(p.x,p.z));it!=m_sunlight_heightmap.end()){
        it->second.evicted_roofs.forget(p.y);
        it->second.top_valid=false;
    }
}
void Light_System::arrival_sources(glm::ivec3 position,const Chunk_Block_Grid& blocks,
                                   std::span<const Block_ID> unpacked,const Arrival_Source_Masks::Prepared* prepared) {
    OC_ZONE("LightSystem::arrival_sources");
    const auto& registry=Block_Registry::get_instance();
    const auto* emission=registry.light_emission_table();
    const size_t capacity=registry.id_capacity();
    std::vector<uint16_t> found_sources,found_torches;
    const auto interesting=[&](Block_ID id){return size_t(id)<capacity &&
        (emission[id]||Torch_Flame::active(static_cast<Block_Types>(id)));};
    if(prepared){
        found_sources.reserve(prepared->emitterCount);found_torches.reserve(prepared->torchCount);
        Arrival_Source_Masks::Prepared::visit(prepared->emit,[&](uint16_t i){found_sources.push_back(i);});
        Arrival_Source_Masks::Prepared::visit(prepared->torch,[&](uint16_t i){found_torches.push_back(i);});
        if(Mesh_Trace::on())Mesh_Trace::point("org_arrival_sources",position,found_sources.size(),found_torches.size(),1);
    }else if(blocks.any_used_block(interesting)){
        if(unpacked.size()!=Chunk_Block_Grid::voxel_count){
            static thread_local std::array<Block_ID,Chunk_Block_Grid::voxel_count> scratch;
            blocks.unpack(scratch.data());unpacked=scratch;
        }
        static_assert(Chunk_Block_Grid::voxel_count<=65536);
        for(size_t i=0;i<unpacked.size();++i){
            const auto id=unpacked[i];if(size_t(id)>=capacity)continue;
            if(emission[id])found_sources.push_back(uint16_t(i));
            if(Torch_Flame::active(static_cast<Block_Types>(id)))found_torches.push_back(uint16_t(i));
        }
    }
    if (found_sources.empty()) m_light_sources.erase(position);
        else m_light_sources[position] = std::move(found_sources);
        if(found_torches.empty())m_torch_sources.erase(position);
        else m_torch_sources[position]=std::move(found_torches);
    // A completely opaque, non-emitting chunk has no incoming or outgoing
    // block-light paths. Skip its arrival pass entirely; a future optical edit
    // still schedules the normal local recompute.
    const auto* transparent=registry.sky_transparent_table();
    if(blocks.any_used_block([&](Block_ID id){return size_t(id)<capacity&&(transparent[id]||emission[id]);}))
        m_chunks_pending_block_light.push_back(position);
}
void Light_System::drain_fluid_edits() {
    constexpr int tile=4;
    for (int n = 0; n < 2 && !m_fluid_light_queue.empty(); ++n) {
        const glm::ivec3 key = m_fluid_light_queue.front();
        m_fluid_light_queue.pop_front();
        const auto it = m_fluid_light_regions.find(key);
        if (it == m_fluid_light_regions.end()) continue;
        const int r = it->second;
        m_fluid_light_regions.erase(it);
        const glm::ivec3 lo = key * tile;
        // Coalesce edits inside the 4^3 fluid tile into the same local-light task.
        // Do not execute a destructive local BFS in the fluid tick.
        const glm::ivec3 anchor{lo.x + tile/2, lo.y + tile/2, lo.z + tile/2};
        queue_local_block_light_edit(anchor.x, anchor.y, anchor.z, r + tile/2);
    }
    OC_PLOT("Fluid light regions pending", m_fluid_light_regions.size());
}
void Light_System::block_changed(glm::ivec3 pos,Block_Types old_type,Block_Types type,bool fluid) {
    const auto& registry=Block_Registry::get_instance();
    const bool* transparency=registry.sky_transparent_table(); // same optical rule as propagation
    const bool same=transparency[static_cast<Block_ID>(old_type)]==transparency[static_cast<Block_ID>(type)];
    const uint8_t before=get_block_props(old_type).light_emission,after=get_block_props(type).light_emission;
    if(same && before==after)return;
    note_light_checkpoint(owner.get_chunk_coords_for_world(pos.x,pos.y,pos.z));
    const int radius=same ? std::max<int>(before,after) : Config::max_light_level;
    if(!fluid){queue_local_block_light_edit(pos.x,pos.y,pos.z,radius);return;}
    constexpr int tile=4;
    const glm::ivec3 region{floor_div_chunk(pos.x,tile),floor_div_chunk(pos.y,tile),floor_div_chunk(pos.z,tile)};
    const auto [it, inserted] = m_fluid_light_regions.try_emplace(region,static_cast<uint8_t>(radius));
    if(inserted){try{m_fluid_light_queue.push_back(region);}catch(...){m_fluid_light_regions.erase(it);throw;}}
    else it->second=std::max<uint8_t>(it->second,static_cast<uint8_t>(radius));
}
bool Light_System::advance_capture(size_t columns) {
    const bool trace=Mesh_Trace::on();
    if(trace)trace_work_state();
    struct WaveTraceEnd{Light_System* self;~WaveTraceEnd(){if(self)self->trace_work_state();}};
    WaveTraceEnd waveEnd{trace?this:nullptr};
    // Capture pauses the regular tick, so it must service every active
    // propagation producer itself. A dormant unloaded edit is not live work.
    if(!m_fluid_light_queue.empty())drain_fluid_edits();
    if(!m_local_block_light.empty()){process_local_block_light();return false;}
    if(owner.m_world_generator&&!owner.m_world_generator->get_dimension().has_sky_light){
        m_columns_pending_sky_recompute.clear();m_pending_sky_seams.clear();
        m_sky_column_slices.clear();m_pending_sky_edits.clear();m_local_sky_light.clear();
    }else if(!m_pending_sky_edits.active_empty()){
        // Coalesce pending edits before starting the final local scratch
        // field; capture has no live input stream to keep this queue growing.
        process_pending_sky_edits(std::max<size_t>(1,columns));
        if(!m_pending_sky_edits.active_empty())return false;
    }
    std::unordered_set<uint64_t> batch;
    if(m_sky_column_slices.active()){
        m_sky_column_slices.advance(Config::world_height_chunks,std::chrono::steady_clock::time_point::max(),
            [](uint64_t,int){return true;},
            [&](uint64_t key,int,bool){batch.insert(key);});
    }
    for(auto it=m_columns_pending_sky_recompute.begin();it!=m_columns_pending_sky_recompute.end()&&batch.size()<columns;){
        batch.insert(*it);it=m_columns_pending_sky_recompute.erase(it);
    }
    recompute_sky_lighting(batch);
    if(!m_columns_pending_sky_recompute.empty())return false;
    advance_sky_seams(columns,std::chrono::steady_clock::time_point::max());
    if(!m_pending_sky_seams.empty())return false;
    if(!m_local_sky_light.empty()){
        process_local_sky_light();
        if(!m_local_sky_light.empty())return false;
    }
    relight_block_light_new_chunks();
    return work_state().stable();
}
