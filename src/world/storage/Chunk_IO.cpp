#include "world/storage/Chunk_IO.h"
#include "world/lighting/Light_Cache_Reuse.h"
#include "world/lighting/Light_Saved_Roofs.h"

#include "utils/logging/Logger.h"
#include "utils/profiling/Mesh_Trace.h"

#include <algorithm>
#include <chrono>
#include <cassert>
#include <cstdlib>
#include <stdexcept>
#include <map>
#include <utility>

namespace {
uint32_t tag_of(uint64_t head) { return static_cast<uint32_t>(head >> 32); }

// Fill gaps in an immutable owner capture on the writer only. Saved levels
// here are *witnesses*, never an authority: the entire guard volume still
// has to satisfy the optical equations, and attachment compares the current
// index again. There is no wave, chunk generation or simulation callback.
Light_Save_Certificate::Encoded certify_checkpoint(Region_File& region,
        const Light_Save_Certificate::Halo& source,
        std::span<const bool> transparent,std::span<const uint8_t> emission){
    namespace C=Light_Save_Certificate;
    namespace R=Resolved_Block_Light_Cache;
    namespace S=Resolved_Sky_Light_Cache;
    using namespace Resolved_Light_Proof;
    std::array<C::Position,D::count> neighbours;
    if(!D::neighbours(source.center,neighbours)||!S::valid(source.center))return {};
    std::array<C::Position,S::max_dependencies> holes;
    std::array<Digest,S::max_dependencies> optics;
    std::array<size_t,S::max_dependencies> layer;
    size_t used=0;
    for(size_t i=1;i<R::count;++i)if(source.absent&(1u<<i)){
        const auto p=neighbours[i-1];
        if(p[1]<Config::world_min_chunk_y||p[1]>Config::world_max_chunk_y)continue;
        holes[used]=p;layer[used++]=i;
    }
    if(source.upper_roofs.size()>S::max_dependencies-R::count)return {};
    if(source.sky_complete)for(size_t i=0;i<source.upper_roofs.size();++i){
        if(source.upper_roofs[i].optics!=no_record)continue;
        holes[used]=S::key_at(source.center,i);layer[used++]=i+R::count;
    }
    if(used&&!region.try_light_optics({holes.data(),used},{optics.data(),used}))return {};
    std::unique_ptr<C::Halo> copy;
    std::vector<Region_File::Key> keys;
    std::vector<Chunk_Block_Grid*> grids;
    std::vector<size_t> order;
    for(size_t i=0;i<used;++i){
        if(optics[i]==no_record)continue;
        if(!copy)copy=std::make_unique<C::Halo>(source);
        const auto p=holes[i];const Region_File::Key key{p[0],p[1],p[2]};
        if(layer[i]<R::count){
            keys.push_back(key);order.push_back(layer[i]);
            grids.push_back(&copy->layers[layer[i]].blocks);continue;
        }
        auto& roof=copy->upper_roofs[layer[i]-R::count];
        roof.optics=optics[i];
        if(!Light_Saved_Roofs::decode(region,p,optics[i],transparent,emission,roof.tops)){
            copy->sky_complete=false;break;
        }
    }
    if(!keys.empty()){
        std::vector<uint8_t> ok;
        std::vector<R::Snapshot> block,sky;
        if(!region.read_batch(keys,grids,ok,&block,&sky))return {};
        static thread_local R::Levels levels;
        for(size_t i=0;i<keys.size();++i){
            if(!ok[i])return {};
            const auto k=order[i];auto& item=copy->layers[k];
            copy->absent&=~(1u<<k);
            item.light.fill(0);
            std::span<const uint8_t> payload;
            R::Stamp bs;S::Stamp ss;
            if(block[i]&&R::split(*block[i],bs,payload)&&R::restore(*block[i],bs,levels))
                item.light.assign_local_block_levels(levels);
            if(sky[i]&&S::split(*sky[i],ss,payload)&&S::restore(*sky[i],ss,levels))
                item.light.assign_resolved_sky_levels(levels);
        }
    }
    return C::certify(copy?*copy:source,transparent,emission);
}
} // namespace

Chunk_IO::Chunk_IO(size_t stage_count)
    : m_stage_count(stage_count),
      m_stages(new Chunk_Block_Grid[stage_count + kReadReserve]),
      m_headers(new Header[stage_count]) {
    // Свободный список: 0 -> 1 -> ... -> stage_count-1.
    for (size_t i = 0; i < stage_count; ++i) {
        m_headers[i].next.store(i + 1 < stage_count ? static_cast<uint32_t>(i + 1) : kNone,
                                std::memory_order_relaxed);
    }
    m_free_head.store(pack(0, stage_count > 0 ? 0 : kNone), std::memory_order_relaxed);
    m_read_free.reserve(kReadReserve);
    for (size_t i = 0; i < kReadReserve; ++i) m_read_free.push_back(static_cast<uint32_t>(stage_count + i));
    // Each admitted item owns one of stage_count write slots. No allocation is
    // needed to transfer or retain those items, including on a failed write.
    m_queue.reserve(stage_count);
    m_failed.reserve(stage_count);
    m_writer_batch.reserve(stage_count);
    m_writer_saved.resize(stage_count);
    m_writer = std::thread(&Chunk_IO::writer_loop, this);
}

Chunk_IO::~Chunk_IO() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_queue_cv.notify_all();
    if (m_writer.joinable()) m_writer.join();
    try { if (!m_failed.empty()) LOG_ERROR("Chunk_IO: shutdown with uncommitted snapshots: " + std::to_string(m_failed.size())); } catch (...) {}
}

uint32_t Chunk_IO::acquire_stage() {
    uint64_t head = m_free_head.load(std::memory_order_acquire);
    while (true) {
        const uint32_t index = static_cast<uint32_t>(head);
        if (index == kNone) return kNone;
        const uint32_t next = m_headers[index].next.load(std::memory_order_relaxed);
        if (m_free_head.compare_exchange_weak(head, pack(tag_of(head) + 1, next),
                                              std::memory_order_acquire, std::memory_order_acquire)) {
            return index;
        }
    }
}

uint32_t Chunk_IO::acquire_stage_wait() {
    std::unique_lock<std::mutex> lock(m_stage_wait_mutex);
    m_stage_available_cv.wait(lock, [this] { return !m_read_free.empty(); });
    const uint32_t index = m_read_free.back();
    m_read_free.pop_back();
    return index;
}

void Chunk_IO::release_stage(uint32_t index) {
    m_stages[index].set_initial_sky_cache({}); // release optional snapshot before publishing slot
    {
        // Меняем состояние под тем же mutex, под которым acquire_stage_wait проверяет predicate.
        std::lock_guard<std::mutex> lock(m_stage_wait_mutex);
        if (index >= m_stage_count) {
            m_read_free.push_back(index);
        } else {
            uint64_t head = m_free_head.load(std::memory_order_acquire);
            do {
                m_headers[index].next.store(static_cast<uint32_t>(head), std::memory_order_relaxed);
            } while (!m_free_head.compare_exchange_weak(head, pack(tag_of(head) + 1, index),
                                                        std::memory_order_release, std::memory_order_acquire));
        }
    }

    // Разбудить disk_reader, если он ждал свободный stage для чтения сохранённого чанка.
    m_stage_available_cv.notify_all();
}

bool Chunk_IO::enqueue_write(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                             const Chunk_Block_Grid& blocks) {
    return enqueue_write_impl(region, key, blocks, false);
}

bool Chunk_IO::enqueue_live_write(const std::shared_ptr<Region_File>& region,const Region_File::Key& key,
        const Chunk_Block_Grid& blocks,Light_Save_Certificate::Snapshot_Ptr light,bool nonblocking,
        Live_Write_Receipt_Ptr receipt) {
    return enqueue_write_impl(region,key,blocks,false,{},true,std::move(light),nonblocking,std::move(receipt));
}

bool Chunk_IO::enqueue_light_checkpoint(const std::shared_ptr<Region_File>& region,
        Light_Save_Certificate::Snapshot_Ptr light, Light_Save_Certificate::Receipt_Ptr receipt){
    if(!region||!light||!light->halo)return false;
    {
        std::unique_lock lock(m_mutex,std::try_to_lock);
        if(!lock||m_stop||m_procedural_pauses||m_light_checkpoint||m_light_checkpoint_inflight)return false;
        m_light_checkpoint=Light_Checkpoint{region,std::move(light),std::move(receipt)};
    }
    m_queue_cv.notify_one();
    return true;
}

Chunk_IO::Procedural_Write_Pause::Procedural_Write_Pause(Chunk_IO& io,bool discard_optional)
    :io_(io),discard_optional_(discard_optional) {
    size_t dropped=0;bool light_dropped=false;
    {
        std::lock_guard lock(io_.m_mutex);
        ++io_.m_procedural_pauses;
        if(discard_optional_){
            io_.m_discard_optional_pauses.fetch_add(1,std::memory_order_release);
            io_.discard_queued_optional_locked(dropped,light_dropped);
        }
    }
    if(dropped||light_dropped){
        io_.m_idle_cv.notify_all();
        Mesh_Trace::event("org_autosave_optional_drop",dropped,light_dropped,0);
    }
}

Chunk_IO::Procedural_Write_Pause::~Procedural_Write_Pause(){
    std::lock_guard lock(io_.m_mutex);
    if(discard_optional_)io_.m_discard_optional_pauses.fetch_sub(1,std::memory_order_release);
    --io_.m_procedural_pauses;
}

void Chunk_IO::discard_queued_optional_locked(size_t& dropped,bool& light_dropped){
    // A coalesced author edit has already cleared procedural on both the
    // queue and index. Never discard such an edit or an in-flight stage.
    std::erase_if(m_queue,[&](const Write_Item& item){
        if(!item.procedural||item.live_write||item.receipt)return false;
        const auto it=m_pending.find(Pending_Key{item.region.get(),item.key});
        if(it!=m_pending.end()&&it->second.stage==item.stage){
            assert(it->second.procedural);
            m_pending.erase(it);
            ++m_write_admission_epoch;
        }
        assert(m_procedural_stages);
        --m_procedural_stages;
        release_stage(item.stage);
        ++dropped;
        return true;
    });
    if(m_light_checkpoint){
        if(m_light_checkpoint->receipt)
            m_light_checkpoint->receipt->channels.store(0,std::memory_order_release);
        m_light_checkpoint.reset();light_dropped=true;
    }
}

bool Chunk_IO::procedural_capacity_locked()const noexcept{
    static const bool bounded=[]{
        const char* flag=std::getenv("OPTICRAFT_ORGASM_CACHE_IO_LIMIT");
        return !flag||flag[0]!='0';
    }();
    return !bounded||m_procedural_stages<(m_stage_count>1?std::max<size_t>(1,m_stage_count/4):0);
}

bool Chunk_IO::enqueue_procedural_write(const std::shared_ptr<Region_File>& region,
                                        const Region_File::Key& key, const Chunk_Block_Grid& blocks,
                                        Initial_Sky_Cache::Snapshot initial_sky,bool nonblocking) {
    return enqueue_write_impl(region, key, blocks, true, std::move(initial_sky),false,{},nonblocking);
}

bool Chunk_IO::enqueue_write_impl(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                                  const Chunk_Block_Grid& blocks, bool procedural,
                                  Initial_Sky_Cache::Snapshot initial_sky, bool live_write,
                                  Light_Save_Certificate::Snapshot_Ptr live_light,bool nonblocking,Live_Write_Receipt_Ptr receipt) {
    if (!region) return false;
    // The live owner is never obliged to wait for queue contention. Probe
    // before copying; validate again under the admission lock after copy.
    if(nonblocking||procedural){
        std::unique_lock probe(m_mutex,std::defer_lock);
        if(nonblocking){if(!probe.try_lock())return false;}else probe.lock();
        if(m_stop||(procedural&&(m_procedural_pauses||!procedural_capacity_locked())))return false;
        if(procedural){
            if(m_pending.count(Pending_Key{region.get(),key}))return false;
            const auto status=region->try_admission(key);
            if(status==Region_File::Admission::Saved||status==Region_File::Admission::Recovery)return false;
        }
    }
    std::optional<Chunk_Block_Grid> snapshot;
    try{
        snapshot.emplace(blocks);
        if(initial_sky)snapshot->set_initial_sky_cache(std::move(initial_sky));
    }catch(const std::bad_alloc&){return false;}
    static_assert(std::is_nothrow_move_assignable_v<Chunk_Block_Grid>);
    {
        std::unique_lock lock(m_mutex,std::defer_lock);
        if(nonblocking){if(!lock.try_lock())return false;}else lock.lock();
        if (m_stop || (procedural && (m_procedural_pauses != 0||!procedural_capacity_locked()))) return false;
        const Pending_Key pending_key{region.get(), key};
        const auto pending = m_pending.find(pending_key);
        // A delayed generator must never replace a queued, in-flight or failed edit.
        // Unknown disk presence is resolved atomically by the region writer.
        if (procedural && (pending != m_pending.end() ||
            [&]{const auto a=region->try_admission(key);return a==Region_File::Admission::Saved||a==Region_File::Admission::Recovery;}())) return false;
        if (pending != m_pending.end()) {
            const auto same = [&](const Write_Item& item) {
                return item.region.get() == region.get() && item.key == key && item.stage == pending->second.stage;
            };
            for (auto* list : {&m_queue, &m_failed}) {
                const auto it = std::find_if(list->begin(), list->end(), same);
                if (it != list->end()) {
                    if(!procedural)m_visual_author_epoch.fetch_add(1,std::memory_order_release);
                    m_stages[it->stage]=std::move(*snapshot);
                    if(it->procedural&&!procedural){assert(m_procedural_stages);--m_procedural_stages;}
                    it->procedural = procedural; // an edit promotes an optional queued snapshot
                    it->live_write = live_write;
                    it->live_light = std::move(live_light);
                    it->certified = {};
                    it->certification_done = false;
                    if(it->receipt)it->receipt->state.store(Live_Write_State::Superseded,std::memory_order_release);
                    it->receipt=std::move(receipt);
                    pending->second.procedural = procedural;
                    ++m_write_admission_epoch;
                    return true; // not in flight, safe to coalesce without another stage
                }
            }
        }
        const uint32_t index = acquire_stage();
        if (index == kNone) return false;
        try {
            if(!procedural)m_visual_author_epoch.fetch_add(1,std::memory_order_release);
            // The stage is private until both queue and pending index agree.
            m_stages[index]=std::move(*snapshot);
            m_queue.push_back({region,key,index,procedural,live_write,std::move(live_light),{},false,std::move(receipt)});
            try { m_pending.insert_or_assign(pending_key,Pending_Value{index, procedural}); }
            catch (...) { m_queue.pop_back(); throw; }
            if(procedural)++m_procedural_stages;
            ++m_write_admission_epoch;
        } catch (const std::bad_alloc&) {
            release_stage(index);
            return false;
        }
    }
    m_queue_cv.notify_one();
    return true;
}

Chunk_Residency::Visual_Validation Chunk_IO::try_visual_records(const std::shared_ptr<Region_File>& region,
        std::span<const Chunk_Residency::Visual_Record> records,uint64_t* authorProof){
    using V=Chunk_Residency::Visual_Validation;
    if(!region)return V::Changed;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock){
        // The pending queue is unchanged since a successful authored check.
        // Procedural insert-only work cannot overwrite these existing saved
        // records. Still revalidate their exact region identities, and sample
        // the authored-admission epoch both before and after the index read.
        const auto before=m_visual_author_epoch.load(std::memory_order_acquire);
        if(!authorProof||!*authorProof||*authorProof!=before)return V::Busy;
        const auto status=region->try_visual_records(records);
        if(m_visual_author_epoch.load(std::memory_order_acquire)!=before)return V::Busy;
        return status;
    }
    if(m_stop)return V::Busy;
    for(const auto& r:records)if(m_pending.count(Pending_Key{region.get(),{r.x,r.y,r.z}}))return V::Changed;
    const auto status=region->try_visual_records(records);
    if(status==V::Match&&authorProof)*authorProof=m_visual_author_epoch.load(std::memory_order_acquire);
    return status;
}

std::optional<uint64_t> Chunk_IO::try_visual_records_mask(const std::shared_ptr<Region_File>& region,
        std::span<const Chunk_Residency::Visual_Record> records,uint64_t& authorProof,uint64_t& authorMask){
    if(!region||records.size()>64)return std::nullopt;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock){
        const auto before=m_visual_author_epoch.load(std::memory_order_acquire);
        if(!authorProof||authorProof!=before)return std::nullopt;
        const auto mask=region->try_visual_records_mask(records);
        if(!mask||m_visual_author_epoch.load(std::memory_order_acquire)!=before)return std::nullopt;
        return *mask&authorMask;
    }
    if(m_stop)return std::nullopt;
    uint64_t eligible=0;
    for(size_t i=0;i<records.size();++i){
        const auto& r=records[i];
        if(!m_pending.count(Pending_Key{region.get(),{r.x,r.y,r.z}}))eligible|=uint64_t{1}<<i;
    }
    const auto mask=region->try_visual_records_mask(records);
    // Queue admission proof is independent of the region identity proof.
    authorProof=m_visual_author_epoch.load(std::memory_order_acquire);
    authorMask=eligible;
    if(!mask)return std::nullopt;
    return *mask&eligible;
}

Region_File::Admission Chunk_IO::try_admission(const std::shared_ptr<Region_File>& region,const Region_File::Key& key){
    using A=Region_File::Admission;
    if(!region)return A::Unknown;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock||m_stop)return A::Unknown;
    // Retain the short queue lock for the *nonblocking* index check, so
    // pending author writes cannot race an absence/recovery certificate.
    if(m_pending.count(Pending_Key{region.get(),key}))return A::Saved;
    return region->try_admission(key);
}

bool Chunk_IO::has_saved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_pending.count(Pending_Key{region.get(), key})) return true;
    }
    // Замок очереди уже отпущен: писатель держит замок региона, и вложенных захватов быть не должно.
    return region && region->cached_presence(key) != Region_File::Presence::Absent;
}

bool Chunk_IO::confirm_recovery_snapshot(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    if(!region) return false;
    {
        std::lock_guard lock(m_mutex);
        if(m_pending.count(Pending_Key{region.get(),key})) return false;
    }
    return region->recovery_snapshot_cached(key);
}

bool Chunk_IO::confirm_unsaved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    if (!region) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_pending.count(Pending_Key{region.get(),key})) return false;
    }
    return region->cached_presence(key) == Region_File::Presence::Absent;
}

bool Chunk_IO::try_confirm_unsaved_column(const std::shared_ptr<Region_File>& region,int x,int z,int min_y,int max_y){
    if(!region||min_y<Config::world_min_chunk_y||max_y>Config::world_max_chunk_y||min_y>max_y)return false;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock||m_stop)return false;
    for(int y=min_y;y<=max_y;++y)if(m_pending.contains({region.get(),{x,y,z}}))return false;
    return region->try_cached_column_absent(x,z,min_y,max_y);
}

bool Chunk_IO::try_confirm_visual_column(const std::shared_ptr<Region_File>& region,int x,int z,int min_y,int max_y){
    if(!region||min_y<Config::world_min_chunk_y||max_y>Config::world_max_chunk_y||min_y>max_y)return false;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock||m_stop)return false;
    for(int y=min_y;y<=max_y;++y){
        const auto i=m_pending.find({region.get(),{x,y,z}});
        if(i!=m_pending.end()&&!i->second.procedural)return false;
    }
    return region->try_cached_column_reproducible(x,z,min_y,max_y);
}
bool Chunk_IO::try_light_optics(const std::shared_ptr<Region_File>& region,
        std::span<const Block_Light_Dependency::Position> positions,
        std::span<Resolved_Light_Proof::Digest> out){
    if(!region||positions.size()>Resolved_Sky_Proof::max_dependencies)return false;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock||m_stop)return false;
    for(const auto p:positions)
        if(m_pending.contains({region.get(),{p[0],p[1],p[2]}}))return false;
    return region->try_light_optics(positions,out);
}

bool Chunk_IO::capture_block_light_dependencies(const std::shared_ptr<Region_File>& region,
        const Region_File::Key& center,Block_Light_Dependency::Stamp& out) {
    namespace D=Block_Light_Dependency;
    if(!region)return false;
    std::array<D::Position,D::count> neighbours;
    if(!D::neighbours({center.x,center.y,center.z},neighbours))return false;
    const auto pending=[&](){ // queue lock required
        if(m_pending.contains({region.get(),center}))return true;
        for(auto p:neighbours)if(m_pending.contains({region.get(),{p[0],p[1],p[2]}}))return true;
        return false;
    };
    uint64_t epoch;
    {
        std::lock_guard lock(m_mutex);
        if(m_stop||pending())return false;
        epoch=m_write_admission_epoch;
    }
    D::Stamp next;
    if(!region->capture_block_light_dependencies(center,next))return false;
    {
        std::lock_guard lock(m_mutex);
        if(m_stop||epoch!=m_write_admission_epoch||pending())return false;
    }
    out=next;return true;
}

Region_File::Resolved_Light_Result Chunk_IO::read_resolved_block_light(
    const std::shared_ptr<Region_File>& region,const Region_File::Key& center,
    Resolved_Block_Light_Cache::Levels& out,
    Resolved_Block_Light_Cache::Stamp* proof,bool build_on_miss,
    const Region_File::Resolved_Light_Input* input){
    using Result=Region_File::Resolved_Light_Result;
    namespace D=Block_Light_Dependency;
    if(!region)return Result::Unavailable;
    std::array<D::Position,D::count> neighbours;
    if(!D::neighbours({center.x,center.y,center.z},neighbours))return Result::Unavailable;
    const auto pending=[&](){
        if(m_pending.contains({region.get(),center}))return true;
        for(auto p:neighbours)if(m_pending.contains({region.get(),{p[0],p[1],p[2]}}))return true;
        return false;
    };
    uint64_t epoch;
    {
        std::lock_guard lock(m_mutex);
        if(m_stop||pending())return Result::Unavailable;
        epoch=m_write_admission_epoch;
    }
    Resolved_Block_Light_Cache::Levels next;
    Resolved_Block_Light_Cache::Stamp stamp;
    // A recovery snapshot must retain its GPU provenance until CPU publication.
    if(build_on_miss&&region->recovery_snapshot_cached(center))build_on_miss=false;
    const auto result=region->resolve_saved_block_light(center,next,build_on_miss,nullptr,&stamp,input);
    if(result==Result::Unavailable)return result;
    {
        std::lock_guard lock(m_mutex);
        if(m_stop||epoch!=m_write_admission_epoch||pending())return Result::Unavailable;
    }
    out=next;if(proof)*proof=stamp;return result;
}

Region_File::Resolved_Light_Result Chunk_IO::read_resolved_sky_light(
    const std::shared_ptr<Region_File>& region,const Region_File::Key& center,
    Resolved_Sky_Light_Cache::Levels& out,bool has_sky,
    Resolved_Sky_Light_Cache::Stamp* proof,bool build_on_miss,
    const Region_File::Resolved_Light_Input* input){
    namespace S=Resolved_Sky_Light_Cache;
    using Result=Region_File::Resolved_Light_Result;
    const S::Position pos{center.x,center.y,center.z};
    const auto count=S::dependency_count(pos);
    if(!region||!has_sky||!count||(input&&!input->snapshot&&!build_on_miss))return Result::Unavailable;
    const auto pending=[&](){for(size_t i=0;i<count;++i){auto p=S::key_at(pos,i);
        if(m_pending.contains({region.get(),{p[0],p[1],p[2]}}))return true;}return false;};
    uint64_t epoch;
    {std::lock_guard lock(m_mutex);if(m_stop||pending())return Result::Unavailable;epoch=m_write_admission_epoch;}
    S::Levels next;S::Stamp stamp;
    if(build_on_miss&&region->recovery_snapshot_cached(center))build_on_miss=false;
    const auto result=region->resolve_saved_sky_light(center,next,has_sky,build_on_miss,nullptr,&stamp,input);
    if(result==Result::Unavailable)return result;
    {std::lock_guard lock(m_mutex);if(m_stop||epoch!=m_write_admission_epoch||pending())return Result::Unavailable;}
    out=next;if(proof)*proof=std::move(stamp);return result;
}

void Chunk_IO::read_batch(const std::shared_ptr<Region_File>& region,
                          const std::vector<Region_File::Key>& keys, std::vector<uint32_t>& stages,
                          std::vector<Resolved_Block_Light_Cache::Snapshot>* resolved,
                          std::vector<Resolved_Sky_Light_Cache::Snapshot>* sky,
                          std::vector<uint8_t>* procedural_cache) {
    if (keys.size() > kReadReserve) throw std::invalid_argument("Chunk_IO: read batch exceeds reserve");
    stages.assign(keys.size(), kNone);
    if(procedural_cache)procedural_cache->assign(keys.size(),0);
    if(resolved)resolved->assign(keys.size(),{});
    if(sky)sky->assign(keys.size(),{});
    if (!region || keys.empty()) return;

    std::vector<size_t> disk_index;
    std::vector<Region_File::Key> read_keys;
    std::vector<Chunk_Block_Grid*> read_outs;
    disk_index.reserve(keys.size());
    read_keys.reserve(keys.size());
    read_outs.reserve(keys.size());

    // Сначала резервируем выходной stage для каждого ключа. Если чанк ещё находится
    // в очереди записи, копируем наиболее свежую версию прямо из её буфера. Если запись
    // уже завершилась, читаем этот же ключ с диска ниже, одним упорядоченным batch-вызовом.
    // Важное отличие от прежней логики: исчерпание пула теперь приводит к ожиданию, а не к
    // возврату kNone, который Chunk_Manager ошибочно трактовал как «чанка нет — генерировать».
    // Reserve the whole batch atomically. Two concurrent readers must not each
    // hold a partial batch while waiting for the other one's read slots.
    {
        std::unique_lock lock(m_stage_wait_mutex);
        m_stage_available_cv.wait(lock, [&] { return m_read_free.size() >= keys.size(); });
        for (auto& index : stages) {
            index = m_read_free.back();
            m_read_free.pop_back();
        }
    }
    try {
        for (size_t i = 0; i < keys.size(); ++i) {
            const uint32_t output_stage = stages[i];

            bool copied_from_pending = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                const auto it = m_pending.find(Pending_Key{region.get(), keys[i]});
                if (it != m_pending.end() && !it->second.procedural) {
                    // Пока удерживается m_mutex, писатель не может удалить запись из pending
                    // и освободить её stage; поэтому источник остаётся валидным на всё копирование.
                    m_stages[output_stage] = m_stages[it->second.stage];
                    copied_from_pending = true;
                }
            }

            if (!copied_from_pending) {
                disk_index.push_back(i);
                read_keys.push_back(keys[i]);
                read_outs.push_back(&m_stages[output_stage]);
            }
        }

        if (read_keys.empty()) return;

        // Region_File сам сортирует ключи по секторам на диске, уменьшая количество seek.
        std::vector<uint8_t> ok;
        std::vector<Resolved_Block_Light_Cache::Snapshot> disk_resolved;
        std::vector<Resolved_Sky_Light_Cache::Snapshot> disk_sky;
        std::vector<uint8_t> disk_procedural;
        region->read_batch(read_keys, read_outs, ok,resolved?&disk_resolved:nullptr,sky?&disk_sky:nullptr,
                           procedural_cache?&disk_procedural:nullptr);
        if(procedural_cache)for(size_t j=0;j<disk_index.size();++j)
            if(ok[j])(*procedural_cache)[disk_index[j]]=disk_procedural[j];
        if(sky)for(size_t j=0;j<disk_index.size();++j)
            if(ok[j])(*sky)[disk_index[j]]=std::move(disk_sky[j]);
        if(resolved)for(size_t j=0;j<disk_index.size();++j)
            if(ok[j])(*resolved)[disk_index[j]]=std::move(disk_resolved[j]);
        // A procedural stage is only a cache candidate, not proof of absence
        // on disk. In particular a cold index or a concurrent GPU write may
        // cause the insert-only writer to skip it. Never expose it as saved data.
        // Recheck authoritative CPU writes admitted while disk I/O was running.
        // An overlapping write that has already completed may be linearized
        // after the disk read; the caller still owns key publication ordering.
        {
            std::lock_guard lock(m_mutex);
            for (size_t j = 0; j < disk_index.size(); ++j) {
                const auto i = disk_index[j];
                const auto it = m_pending.find(Pending_Key{region.get(), keys[i]});
                if (it != m_pending.end() && !it->second.procedural) {
                    m_stages[stages[i]] = m_stages[it->second.stage];
                    if(resolved)(*resolved)[i].reset(); // pending blocks have no durable resolved proof
                    if(sky)(*sky)[i].reset();
                    if(procedural_cache)(*procedural_cache)[i]=0;
                    ok[j] = 1;
                }
            }
        }
        for (size_t j = 0; j < disk_index.size(); ++j) {
            if (!ok[j]) {
                // kNone means read failed OR absent. Caller must confirm absence before generation.
                release_stage(stages[disk_index[j]]);
                stages[disk_index[j]] = kNone;
            }
        }
    } catch (...) {
        for (auto& index : stages) {
            if (index != kNone) release_stage(index);
            index = kNone;
        }
        throw;
    }
}

bool Chunk_IO::capture_pending_checkpoint(const std::filesystem::path& root,Checkpoint_Chunk_Overlay& out,bool* busy) {
    if(busy)*busy=false;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock){if(busy)*busy=true;return false;}
    if(m_stop)return false;
    // Writer may attach a derived light cache only while holding this mutex.
    // Slots remain pinned by the writer until it removes the pending record.
    for(const auto& [key,value]:m_pending){
        if(value.procedural)continue;
        if(!key.region||value.stage>=m_stage_count||
           !out.add(key.region->path().lexically_relative(root),key.key,m_stages[value.stage]))return false;
    }
    return true;
}

bool Chunk_IO::drain() {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_idle_cv.wait(lock, [this] { return m_queue.empty() && !m_light_checkpoint && !m_busy && !m_retry_failed; });
    if (!m_failed.empty()) {
        m_retry_failed = true;
        m_queue_cv.notify_one();
        m_idle_cv.wait(lock, [this] { return m_queue.empty() && !m_light_checkpoint && !m_busy && !m_retry_failed; });
    }
    return m_failed.empty();
}

void Chunk_IO::writer_loop() {
    while (true) {
        auto& batch = m_writer_batch;
        auto& saved = m_writer_saved;
        batch.clear();
        std::optional<Light_Checkpoint> checkpoint;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            const auto ready = [this] { return m_stop || m_retry_failed || !m_queue.empty() || bool(m_light_checkpoint); };
            if (m_failed.empty()) m_queue_cv.wait(lock, ready);
            else m_queue_cv.wait_for(lock, std::chrono::seconds(1), ready);
            if (m_stop && m_queue.empty() && m_failed.empty() && !m_light_checkpoint) return;
            // Retry only on timeout, explicit drain, or shutdown. A busy producer must not
            // cause a tight loop of failing disk operations.
            if (m_retry_failed || m_stop || m_queue.empty()) {
                batch.swap(m_failed);
                m_retry_failed = false;
            }
            for (auto& item : m_queue) batch.push_back(std::move(item));
            m_queue.clear();
            checkpoint=std::move(m_light_checkpoint);m_light_checkpoint.reset();
            m_light_checkpoint_inflight=bool(checkpoint);
            m_busy = true;
        }
        std::fill_n(saved.begin(), batch.size(), uint8_t{0});
        try {
            // Mandatory edits across all regions precede optional cache groups.
            std::map<std::pair<bool,const Region_File*>, std::vector<size_t>> groups;
            for (size_t i = 0; i < batch.size(); ++i)
                groups[{batch[i].procedural,batch[i].region.get()}].push_back(i);
            for (const auto& [group, indices] : groups) {
                const bool procedural = group.first;
                // Once an optional region group starts, finish it normally.
                // Not-yet-started groups can be regenerated; normal cleanup
                // releases their stages and latest pending marker (saved=0).
                if(procedural&&m_discard_optional_pauses.load(std::memory_order_acquire)){
                    Mesh_Trace::event("org_autosave_optional_drop",indices.size(),0,1);
                    continue;
                }
                std::vector<Region_File::Key> keys;
                std::vector<const Chunk_Block_Grid*> blocks;
                std::vector<Resolved_Block_Light_Cache::Snapshot> final_block;
                std::vector<Resolved_Sky_Light_Cache::Snapshot> final_sky;
                // In-flight stages are pinned until the writer finishes. Build
                // optional light outside the mutex, publish only the immutable
                // cache pointer under the same mutex as pending readers. No block
                // copies, no compute under the queue lock, retries reuse the cache.
                for (size_t i : indices) {
                    keys.push_back(batch[i].key);
                    auto& stage=m_stages[batch[i].stage];
                    auto& item=batch[i];
                    if(item.live_write && !item.certification_done){
                        item.certification_done=true;
                        if(item.live_light&&item.live_light->halo)try{
                            const auto& registry=Block_Registry::get_instance();
                            const auto& halo=*item.live_light->halo;
                            // Captured together on the owner. Recheck target identity
                            // before attaching a certificate to this stage.
                            Resolved_Block_Light_Cache::Digest a,b;
                            const std::span<const bool> t(registry.sky_transparent_table(),registry.id_capacity());
                            const std::span<const uint8_t> e(registry.light_emission_table(),registry.id_capacity());
                            if(halo.center==Resolved_Light_Proof::D::Position{item.key.x,item.key.y,item.key.z}&&
                               Resolved_Block_Light_Cache::fingerprint(stage,t,e,a)&&
                               Resolved_Block_Light_Cache::fingerprint(halo.layers[0].blocks,t,e,b)&&a==b)
                                item.certified=Light_Save_Certificate::certify(halo,t,e);
                        }catch(const std::bad_alloc&){} // optional cache
                    }
                    final_block.push_back(item.certified.block);
                    final_sky.push_back(item.certified.sky);
                    if(!procedural && !stage.initial_sky_cache())try {
                        namespace Cache=Local_Block_Light_Cache;
                        const auto& registry=Block_Registry::get_instance();
                        const std::span<const uint8_t> emission(registry.light_emission_table(),registry.id_capacity());
                        const std::span<const bool> transparent(registry.sky_transparent_table(),registry.id_capacity());
                        const auto& region=batch[i].region;
                        // Read only a previous saved record; pending snapshots never
                        // become the authority for an unrelated optical field.
                        Light_Cache_Reuse::Result reused;
                        if(region->cached_presence(batch[i].key)==Region_File::Presence::Present){
                            static thread_local Chunk_Block_Grid previous;
                            if(region->read_light_cache_candidate(batch[i].key,previous))
                                reused=Light_Cache_Reuse::reuse(previous,stage,transparent,emission);
                        }
                        auto cache=std::move(reused.local);
                        // IO never launches a lighting solver, even for generic
                        // writes. Only an existing local cache or an explicitly
                        // supplied, certified zero-incoming field may be stored.
                        if(!cache&&item.live_light&&stage.any_used_block([&](Block_ID id){return id<emission.size()&&emission[id]!=0;})){
                            static thread_local Cache::Levels levels;
                            if(Light_Save_Certificate::local_block(stage,item.live_light->target,transparent,emission,levels))
                                cache=Cache::encode_local(reused.sky,stage.palette(),transparent,emission,levels);
                        }
                        if(!cache)cache=std::move(reused.sky);
                        if(cache){
                            std::lock_guard lock(m_mutex);
                            stage.set_initial_sky_cache(std::move(cache));
                        }
                    }catch(const std::bad_alloc&){} // never fail an authored save for optional light
                    item.live_light.reset(); // release captured halo after the one validation
                    blocks.push_back(&stage);
                }
                const auto& region = batch[indices.front()].region;
                bool ok = false;
                for (int attempt = 0; attempt < 3 && !ok; ++attempt)
                    ok = procedural ? region->write_procedural_batch(keys, blocks) : region->write_batch_if_changed(keys, blocks,final_block,final_sky);
                if (ok) for (size_t i : indices) saved[i] = 1;
                else {
                    for (size_t j = 0; j < indices.size(); ++j) {
                        bool one = false;
                        if (procedural) {
                            // Use the same insert-only contract in the fallback route.
                            const std::vector<Region_File::Key> one_key{keys[j]};
                            const std::vector<const Chunk_Block_Grid*> one_block{blocks[j]};
                            for (int attempt = 0; attempt < 3 && !one; ++attempt)
                                one = region->write_procedural_batch(one_key, one_block);
                        } else {
                            const std::vector<Region_File::Key> one_key{keys[j]};
                            const std::vector<const Chunk_Block_Grid*> one_block{blocks[j]};
                            for (int attempt = 0; attempt < 3 && !one; ++attempt)
                                one = region->write_batch_if_changed(one_key,one_block,
                                    std::span(final_block).subspan(j,1),std::span(final_sky).subspan(j,1));
                        }
                        saved[indices[j]] = one;
                    }
                }
            }
        } catch (...) {
            // Any unconfirmed item remains pending; confirmed groups keep their
            // success bits. The next retry can run even after allocation failure.
        }
        // Mandatory writes always run first. An optional checkpoint never
        // replaces the authoritative record. Return a durable channel mask
        // so the owner can retry a rejected/incomplete certificate later.
        if(checkpoint){
            uint8_t attached=0;
            const bool discard=m_discard_optional_pauses.load(std::memory_order_acquire)!=0;
            if(discard)Mesh_Trace::event("org_autosave_optional_drop",0,1,1);
            else try{
                const auto& halo=*checkpoint->light->halo;
                const auto& registry=Block_Registry::get_instance();
                const bool trace=Mesh_Trace::on();
                const auto began=trace?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
                auto cert=certify_checkpoint(*checkpoint->region,halo,
                    {registry.sky_transparent_table(),registry.id_capacity()},
                    {registry.light_emission_table(),registry.id_capacity()});
                const uint8_t certified=uint8_t((cert.block?Light_Save_Certificate::block_saved:0)|
                    (cert.sky?Light_Save_Certificate::sky_saved:0));
                if(!checkpoint->region->attach_verified_light({halo.center[0],halo.center[1],halo.center[2]},
                    std::move(cert.block),std::move(cert.sky),&attached))attached=0;
                // A missing proof and a failed durable attach are different
                // pipeline outcomes, even when both yield an empty receipt.
                if(trace)Mesh_Trace::event("org_light_certificate_validation",halo.center[0],halo.center[1],halo.center[2],
                    certified,attached,std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-began).count());
            }catch(...){attached=0;}
            if(checkpoint->receipt)checkpoint->receipt->channels.store(attached,std::memory_order_release);
        }
        checkpoint.reset();
        bool stopping = false;
        size_t failed_count = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (size_t i = 0; i < batch.size(); ++i) {
                auto& item = batch[i];
                const auto it = m_pending.find(Pending_Key{item.region.get(), item.key});
                const bool latest = it != m_pending.end() && it->second.stage == item.stage;
                if (!saved[i] && latest && !item.procedural) {
                    m_failed.push_back(std::move(item)); // required edit retains its exact snapshot
                    continue;
                }
                // A failed insert-only procedural cache is reproducible. Drop
                // its stage and pending marker; it cannot hold an authored
                // checkpoint behind repeated optional failures. Region flush
                // remains the mandatory durability barrier for staged indices.
                if(item.receipt)item.receipt->state.store(
                    saved[i]&&latest?Live_Write_State::Durable:Live_Write_State::Superseded,std::memory_order_release);
                if (latest) m_pending.erase(it);
                if(item.procedural){assert(m_procedural_stages);--m_procedural_stages;}
                release_stage(item.stage);
            }
            failed_count = m_failed.size();
            m_light_checkpoint_inflight=false;
            m_busy = false;
            stopping = m_stop && m_queue.empty() && !m_light_checkpoint;
            if(stopping)for(auto& item:m_failed)if(item.receipt)
                item.receipt->state.store(Live_Write_State::Failed,std::memory_order_release);
        }
        m_idle_cv.notify_all();
        try { if (failed_count) LOG_ERROR("Chunk_IO: retained uncommitted snapshots: " + std::to_string(failed_count)); } catch (...) {}
        if (stopping) return; // never hang the process on permanent storage failure
    }
}
