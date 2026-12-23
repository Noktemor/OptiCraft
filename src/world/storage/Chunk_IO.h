#ifndef OPTICRAFT_CHUNK_IO_H
#define OPTICRAFT_CHUNK_IO_H

// Буферный слой между чанками и диском.
//
// Зачем: чанк не должен ждать диск. Выгрузка копирует блоки в маленький буфер и сразу возвращает
// управление; писатель в отдельном потоке записывает накопившуюся пачку по регионам, одним захватом
// региона и одним сбросом индекса на пачку. Загрузка тоже пачками: читатель поднимает все чанки
// региона за один проход, в порядке расположения на диске, в буферы; чанки, которые ещё стоят в
// очереди записи, отдаются из буфера очереди, чтобы не читать устаревшую копию с диска.
//
// Буферы — фиксированный пул, выделяется один раз. Список свободных — стек без замков (тот же приём,
// что у Chunk_Slot_Pool: версия в голове защищает от ABA). Очередь записи — один мьютекс, но работает
// пачками, поэтому захватов мало.

#include "world/chunks/Chunk.h"
#include "world/storage/Region_File.h"
#include "world/storage/Checkpoint_Chunk_Overlay.h"
#include "world/lighting/Light_Save_Certificate.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

class Chunk_IO {
public:
    static constexpr size_t kReadReserve = 64;
    static constexpr uint32_t kNone = std::numeric_limits<uint32_t>::max();

    explicit Chunk_IO(size_t stage_count = 256);
    ~Chunk_IO();

    Chunk_IO(const Chunk_IO&) = delete;
    Chunk_IO& operator=(const Chunk_IO&) = delete;

    // Буфер из пула. kNone — буферы кончились (вызывающий обходит буферы сам).
    uint32_t acquire_stage();
    // Резерв чтения независим от пула записи; этот вариант ждёт свободный буфер чтения.
    // Загрузка уже сохранённого чанка не должна превращаться в генерацию только
    // потому, что все временные буферы сейчас заняты асинхронной записью.
    uint32_t acquire_stage_wait();
    void release_stage(uint32_t index);
    Chunk_Block_Grid& stage(uint32_t index) { return m_stages[index]; }

    // Копирует блоки в буфер и ставит запись в очередь. false — буферов нет: сохраняйте исходный чанк и повторите позже.
    bool enqueue_write(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                       const Chunk_Block_Grid& blocks);

    enum class Live_Write_State : uint8_t { Pending, Durable, Superseded, Failed };
    struct Live_Write_Receipt {
        std::atomic<Live_Write_State> state{Live_Write_State::Pending};
    };
    using Live_Write_Receipt_Ptr=std::shared_ptr<Live_Write_Receipt>;
    // Simulation path: the optional immutable light snapshot is already computed.
    // A rejected certificate never prevents saving authored blocks. An optional
    // receipt acknowledges this exact accepted snapshot after its region flush,
    // or marks it superseded when a later snapshot takes ownership.
    // Receipts are single-use; a rejected admission never takes ownership.
    bool enqueue_live_write(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
        const Chunk_Block_Grid& blocks, Light_Save_Certificate::Snapshot_Ptr light,bool nonblocking=false,
        Live_Write_Receipt_Ptr receipt={});

    // One optional checkpoint slot. It is not an authored pending write and
    // never becomes a source of block data for readers.
    bool enqueue_light_checkpoint(const std::shared_ptr<Region_File>& region,
        Light_Save_Certificate::Snapshot_Ptr light, Light_Save_Certificate::Receipt_Ptr receipt={});

    // Необязательный кэш генератора. Во время checkpoint новые записи кэша
    // отклоняются, но публикация сгенерированного чанка продолжается.
    bool enqueue_procedural_write(const std::shared_ptr<Region_File>& region,
                                  const Region_File::Key& key, const Chunk_Block_Grid& blocks,
                                  Initial_Sky_Cache::Snapshot initial_sky = {},bool nonblocking=false);
    class Procedural_Write_Pause {
        Chunk_IO& io_;
        const bool discard_optional_;
        explicit Procedural_Write_Pause(Chunk_IO& io,bool discard_optional);
        friend class Chunk_IO;
    public:
        Procedural_Write_Pause(const Procedural_Write_Pause&) = delete;
        Procedural_Write_Pause& operator=(const Procedural_Write_Pause&) = delete;
        ~Procedural_Write_Pause();
    };
    // Blocking/manual checkpoint preserves previously admitted optional writes.
    // Background capture may abandon reproducible, not-yet-started cache work.
    [[nodiscard]] Procedural_Write_Pause pause_procedural_writes(bool discard_optional=false) {
        return Procedural_Write_Pause(*this,discard_optional);
    }

    // Known saved/pending OR storage unavailable; false only for confirmed absence.
    bool has_saved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key);
    Region_File::Admission try_admission(const std::shared_ptr<Region_File>& region,const Region_File::Key& key);
    uint64_t visual_author_epoch()const noexcept{return m_visual_author_epoch.load(std::memory_order_acquire);}
    // Proof is owned by one immutable ordered record list, never reused for another list.
    std::optional<uint64_t> try_visual_records_mask(const std::shared_ptr<Region_File>& region,
        std::span<const Chunk_Residency::Visual_Record> records,uint64_t& authorProof,uint64_t& authorMask);
    Chunk_Residency::Visual_Validation try_visual_records(const std::shared_ptr<Region_File>& region,
        std::span<const Chunk_Residency::Visual_Record> records,uint64_t* authorProof=nullptr);
    bool try_has_saved(const std::shared_ptr<Region_File>& region,const Region_File::Key& key){
        return region&&try_admission(region,key)!=Region_File::Admission::Absent;
    }
    bool try_confirm_unsaved(const std::shared_ptr<Region_File>& region,const Region_File::Key& key){
        return try_admission(region,key)==Region_File::Admission::Absent;
    }
    bool try_confirm_recovery_snapshot(const std::shared_ptr<Region_File>& region,const Region_File::Key& key){
        return try_admission(region,key)==Region_File::Admission::Recovery;
    }
    // Unlike !has_saved, unavailable/unopened storage is not an absence proof.
    // Caller must already exclude new producers for this key.
    bool confirm_recovery_snapshot(const std::shared_ptr<Region_File>& region, const Region_File::Key& key);
    bool confirm_unsaved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key);
    bool try_confirm_unsaved_column(const std::shared_ptr<Region_File>& region,int x,int z,int min_y,int max_y);
    // Visual-only, not a procedural generation/promotion admission proof.
    bool try_confirm_visual_column(const std::shared_ptr<Region_File>& region,int x,int z,int min_y,int max_y);

    // Owner revalidation after worker handoff. No disk lock, wait or IO.
    bool try_light_optics(const std::shared_ptr<Region_File>& region,
        std::span<const Block_Light_Dependency::Position> positions,
        std::span<Resolved_Light_Proof::Digest> out);

    // Worker-only conservative disk proof. No queue mutex is held while
    // acquiring the region's disk lock. Reject pending writes in the halo,
    // or any new admission during sampling. Owner still checks live edits.
    bool capture_block_light_dependencies(const std::shared_ptr<Region_File>& region,
        const Region_File::Key& center,Block_Light_Dependency::Stamp& out);

    // Worker-only lookup of a durable final field. Reject any pending halo
    // writes or concurrent queue admission; owner must still validate live edits.
    // Worker only; durable sky proof, not permission to publish into live RAM.
    Region_File::Resolved_Light_Result read_resolved_sky_light(
        const std::shared_ptr<Region_File>& region,const Region_File::Key& center,
        Resolved_Sky_Light_Cache::Levels& out,bool has_sky,
        Resolved_Sky_Light_Cache::Stamp* proof=nullptr,bool build_on_miss=false,
        const Region_File::Resolved_Light_Input* input=nullptr);
    Region_File::Resolved_Light_Result read_resolved_block_light(
        const std::shared_ptr<Region_File>& region,const Region_File::Key& center,
        Resolved_Block_Light_Cache::Levels& out,
        Resolved_Block_Light_Cache::Stamp* proof=nullptr,bool build_on_miss=false,
        const Region_File::Resolved_Light_Input* input=nullptr);

    // Читает пачку. stages[i] — буфер с блоками чанка keys[i] (его потом надо release_stage)
    // или kNone при отсутствии/ошибке чтения; генерация только после confirm_unsaved.
    void read_batch(const std::shared_ptr<Region_File>& region,
                    const std::vector<Region_File::Key>& keys, std::vector<uint32_t>& stages,
                    std::vector<Resolved_Block_Light_Cache::Snapshot>* resolved=nullptr,
                    std::vector<Resolved_Sky_Light_Cache::Snapshot>* sky=nullptr,
                    std::vector<uint8_t>* procedural_cache=nullptr);

    // Ждёт текущую очередь и одну попытку повтора ошибок; false — есть несохранённые снимки.
    bool drain();
    // Parked owner captures only latest mandatory snapshots; leaves queue untouched.
    bool capture_pending_checkpoint(const std::filesystem::path& root,Checkpoint_Chunk_Overlay& out,bool* busy=nullptr);

private:
    struct Write_Item {
        std::shared_ptr<Region_File> region;
        Region_File::Key key;
        uint32_t stage = kNone;
        bool procedural = false;
        bool live_write = false;
        Light_Save_Certificate::Snapshot_Ptr live_light;
        Light_Save_Certificate::Encoded certified;
        bool certification_done = false;
        Live_Write_Receipt_Ptr receipt;
    };

    struct Pending_Key {
        const Region_File* region = nullptr;
        Region_File::Key key;
        bool operator==(const Pending_Key& other) const {
            return region == other.region && key == other.key;
        }
    };
    struct Pending_Key_Hash {
        size_t operator()(const Pending_Key& k) const noexcept {
            return std::hash<const void*>{}(k.region) ^ (Region_File::Key_Hash{}(k.key) * 0x9E3779B97F4A7C15ull);
        }
    };

    struct Header {
        std::atomic<uint32_t> next{kNone};
    };

    bool enqueue_write_impl(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                            const Chunk_Block_Grid& blocks, bool procedural,
                            Initial_Sky_Cache::Snapshot initial_sky = {}, bool live_write=false,
                            Light_Save_Certificate::Snapshot_Ptr live_light={},bool nonblocking=false,
                            Live_Write_Receipt_Ptr receipt={});
    void writer_loop();
    static uint64_t pack(uint32_t tag, uint32_t index) {
        return (static_cast<uint64_t>(tag) << 32) | index;
    }

    size_t m_stage_count;
    std::unique_ptr<Chunk_Block_Grid[]> m_stages;
    std::unique_ptr<Header[]> m_headers;
    std::atomic<uint64_t> m_free_head{0};

    std::mutex m_mutex;
    // Отдельная пара mutex/CV нужна, чтобы ожидание свободного буфера не удерживало
    // m_mutex: писатель использует его при завершении пачки и освобождении stage.
    std::mutex m_stage_wait_mutex;
    std::condition_variable m_stage_available_cv;
    std::condition_variable m_queue_cv;
    std::condition_variable m_idle_cv;
    struct Light_Checkpoint {
        std::shared_ptr<Region_File> region;
        Light_Save_Certificate::Snapshot_Ptr light;
        Light_Save_Certificate::Receipt_Ptr receipt;
    };
    std::optional<Light_Checkpoint> m_light_checkpoint;
    bool m_light_checkpoint_inflight=false;
    std::vector<Write_Item> m_queue;
    std::vector<Write_Item> m_writer_batch; // fixed-capacity scratch, allocated before thread launch
    std::vector<uint8_t> m_writer_saved;
    std::vector<Write_Item> m_failed; // latest uncommitted snapshots retain their write stages
    std::vector<uint32_t> m_read_free; // dedicated read reserve, protected by m_stage_wait_mutex
    size_t m_procedural_pauses = 0; // protected by m_mutex
    std::atomic<size_t> m_discard_optional_pauses{0}; // writer checks between groups, never interrupts IO
    void discard_queued_optional_locked(size_t& dropped,bool& light_dropped);
    size_t m_procedural_stages=0; // includes queued, failed and in-flight cache writes
    bool procedural_capacity_locked()const noexcept;
    bool m_retry_failed = false;
    std::atomic<uint64_t> m_visual_author_epoch{1}; // before potentially authored queue mutation
    uint64_t m_write_admission_epoch = 0; // queue mutex, for two-phase disk proof
    struct Pending_Value {
        uint32_t stage;
        bool procedural;
    };
    std::unordered_map<Pending_Key, Pending_Value, Pending_Key_Hash> m_pending;
    bool m_busy = false;
    bool m_stop = false;
    std::thread m_writer;
};

#endif // OPTICRAFT_CHUNK_IO_H
