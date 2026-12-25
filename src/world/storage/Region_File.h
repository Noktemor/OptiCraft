#ifndef OPTICRAFT_REGION_FILE_H
#define OPTICRAFT_REGION_FILE_H

#include "world/chunks/Chunk.h"
#include "world/storage/Visual_Record.h"
#include "world/storage/Checkpoint_Region_Source.h"
#include "world/lighting/Block_Light_Dependency_Stamp.h"
#include "world/lighting/Resolved_Block_Light_Cache.h"
#include "world/lighting/Resolved_Sky_Light_Cache.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <atomic>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Все чанки одного пресета генерации лежат в ОДНОМ файле вместо отдельного
// c_x_y_z.bin на каждый чанк.
//
// Зачем: при радиусе загрузки 5 и 17 вертикальных чанках вокруг игрока живёт
// больше двух тысяч чанков. Отдельными файлами это две тысячи inode, две тысячи
// open/write/close/rename на каждый проход выгрузки, и каталог, который файловая
// система перестаёт нормально кэшировать. Одним файлом это одна ручка, один seek
// и одна запись.
//
// Формат OPCR v5 (little-endian, совместимое чтение v1/v2/v3/v4):
//   Сектор 0: два слота заголовка по 64 байта, смещения 0 и 256.
//   0 magic, 4 version, 8 sector_size, 12 index_offset (u64),
//   20 index_count, 24/28/32 chunk dimensions, 36 generation (u64),
//   44 CRC32 индекса, 48 CRC32 байтов заголовка [0,48).
//   v3/v4: index_offset/count/CRC описывают каталог пространственных страниц.
//   Запись каталога (24 байта): x/y/z страницы, first_sector, count, CRC32.
//   Страница содержит до 512 чанков (8x8x8), координаты округляются вниз.
//   Далее — сектора payload и локальные таблицы индексов (32 байта на запись).
//   0/4/8 x/y/z, 12 first_sector, 16 sector_count, 20 payload_bytes,
//   24 format (старший бит: наличие CRC), 28 CRC32 payload.
//   v4/v5: 56 bytes/entry: 32/40 optical XXH3-128, 48 optical registry tag (0 = unknown).
//   v5: бит 30 поля format отмечает точно воспроизводимый процедурный кэш.
//   v1/v2 содержат плоский индекс; миграция COW при первой записи.
//
// Commit: COW payload/index -> flush + fsync -> альтернативный заголовок
// -> flush + fsync. Обе валидные ревизии защищены от переиспользования
// секторов. При открытии выбирается новейший корректный заголовок/индекс.
// Оба слота расположены в одном логическом секторе для миграции v1 без
// перемещения старых данных. Потеря всего сектора не восстанавливается.
class Region_File {
public:
    struct Key {
        int x = 0, y = 0, z = 0;
        bool operator==(const Key& other) const {
            return x == other.x && y == other.y && z == other.z;
        }
    };

    struct Key_Hash {
        size_t operator()(const Key& k) const noexcept {
            uint64_t h = static_cast<uint64_t>(static_cast<int64_t>(k.x)) * 0x9E3779B185EBCA87ull;
            h ^= static_cast<uint64_t>(static_cast<int64_t>(k.y)) * 0xC2B2AE3D27D4EB4Full;
            h ^= static_cast<uint64_t>(static_cast<int64_t>(k.z)) * 0x165667B19E3779F9ull;
            h ^= h >> 29;
            return static_cast<size_t>(h ^ (h >> 32));
        }
    };

    // Один Region_File на путь. World_File копируется по значению внутрь
    // Chunk_Manager, поэтому сам файл живёт отдельно и разделяется через
    // shared_ptr — иначе две копии World_File открыли бы один файл дважды.
    static std::shared_ptr<Region_File> get(const std::filesystem::path& path,
                                            const std::filesystem::path& legacy_path = {});
    static void flush_all();
    // Freeze region creation, read-side lazy creation, and writes while copying a world.
    // With a busy output, the background caller cannot wait on a region
    // writer or flush a dirty index. A false result with busy=true is
    // a retryable admission miss, not a failed durable commit.
    static bool checkpoint_under(const std::filesystem::path& directory, const std::function<bool()>& copy,
        bool* busy=nullptr);
    // Захват файлов OPCR под тем же барьером, без чтения данных чанков.
    static bool capture_checkpoint_under(const std::filesystem::path& directory,
        const std::function<bool(Checkpoint_Region_Sources)>& capture,bool* busy=nullptr);
    // Забыть открытые region-файлы внутри каталога (перед удалением мира с диска).
    static void forget_under(const std::filesystem::path& directory);
    const std::filesystem::path& path() const noexcept { return m_path; }

    explicit Region_File(std::filesystem::path path);
    ~Region_File();

    Region_File(const Region_File&) = delete;
    Region_File& operator=(const Region_File&) = delete;

    // Optional provenance is bound to successful, checksummed committed payload read.
    bool read(const Key& key, Chunk_Block_Grid& blocks,bool* procedural_cache=nullptr);
    // Worker-only optional cache lookup; skip records without light, never create a file.
    bool read_light_cache_candidate(const Key& key,Chunk_Block_Grid& blocks);
    bool write(const Key& key, const Chunk_Block_Grid& blocks);
    // GPU recovery/retirement: skip an identical encoded image only after exact
    // comparison; still commit any dirty index from an earlier failed write.
    bool write_if_changed(const Key& key, const Chunk_Block_Grid& blocks);
    // Пакетные операции: замок и сброс индекса один раз на всю пачку. outs[i] / blocks[i] — буферы
    // вызывающего. read_batch сортирует чтения по расположению на диске. ok[i] = 1, если чанк прочитан.
    bool read_batch(const std::vector<Key>& keys, const std::vector<Chunk_Block_Grid*>& outs,
                    std::vector<uint8_t>& ok,
                    std::vector<Resolved_Block_Light_Cache::Snapshot>* resolved=nullptr,
                    std::vector<Resolved_Sky_Light_Cache::Snapshot>* sky=nullptr,
                    std::vector<uint8_t>* procedural_cache=nullptr);
    bool write_batch(const std::vector<Key>& keys, const std::vector<const Chunk_Block_Grid*>& blocks);
    // Insert-only procedural cache; a saved edit or GPU snapshot always wins.
    bool write_procedural_batch(const std::vector<Key>& keys, const std::vector<const Chunk_Block_Grid*>& blocks);
    // Одна фиксация COW для пачки; совпадающие снимки не переписываются.
    bool write_batch_if_changed(const std::vector<Key>& keys, const std::vector<const Chunk_Block_Grid*>& blocks,
        std::span<const Resolved_Block_Light_Cache::Snapshot> block_light={},
        std::span<const Resolved_Sky_Light_Cache::Snapshot> sky_light={});
    // Cache-only COW update: never replaces authored blocks/metadata or GPU
    // recovery records; stale/incomplete certificates are harmless no-ops.
    bool attach_verified_light(const Key& key, Resolved_Block_Light_Cache::Snapshot block,
        Resolved_Sky_Light_Cache::Snapshot sky, uint8_t* attached=nullptr);
    bool contains(const Key& key);
    enum class Presence { Unknown, Absent, Present };
    enum class Admission { Unknown, Absent, Saved, Recovery };
    // A gameplay owner may only consume a confirmed memory-index answer.
    // Lock contention is unknown, never a proof of absence or recovery.
    Admission try_admission(const Key& key) const;
    // Только индекс в памяти: не открывает файл и не ждёт запись/fsync.
    Presence cached_presence(const Key& key) const;
    bool try_cached_column_absent(int x,int z,int min_y,int max_y) const;
    // Visual-only: absence or explicitly reproducible OPCRv5 cache.
    bool try_cached_column_reproducible(int x,int z,int min_y,int max_y) const;
    // One nonblocking sample of the committed, memory-only optical index.
    // Caller must discard the entire output on failure.
    bool try_light_optics(std::span<const Block_Light_Dependency::Position> positions,
                          std::span<Resolved_Light_Proof::Digest> out) const;
    // Durable procedural marker in the CRC-protected v3 format-5 payload.
    // On reopen the marker is a candidate; full CRC and structure are checked on read.
    bool recovery_snapshot_cached(const Key& key) const;
    bool read_recovery_snapshot(const Key& key, Chunk_Block_Grid& blocks);
    // Returns true if a durable marker must be removed by the next CPU save.
    bool invalidate_recovery_snapshot(const Key& key);
    bool write_recovery_batch(const std::vector<Key>& keys, const std::vector<const Chunk_Block_Grid*>& blocks);
    // Worker-only, committed OPCR index view. No payload reads or generation.
    // This is only a disk dependency stamp: pending IO and resident edits
    // must be excluded by the owner before a final light field can be adopted.
    bool capture_block_light_dependencies(const Key& center,Block_Light_Dependency::Stamp& out);
    // Worker-only durable field, not a proof for live/resident data. Missing keys
    // only match explicit holes in the stored dependency stamp.
    // A trusted index describes the committed state, not a scrub of the media. Cache misses can
    // optionally be built and committed under the region writer lock.
    enum class Resolved_Light_Result { Unavailable, Hit, Built };
    struct Resolved_Light_Read_Stats { unsigned payload_reads=0, index_hits=0; };
    // Private worker snapshot from the already CRC-checked batch read.
    struct Resolved_Light_Input {
        Resolved_Block_Light_Cache::Snapshot snapshot;
        Resolved_Block_Light_Cache::Digest optical{};
    };
    Resolved_Light_Result resolve_saved_block_light(const Key& center,
        Resolved_Block_Light_Cache::Levels& out, bool build_on_miss=false,
        Resolved_Light_Read_Stats* stats=nullptr, Resolved_Block_Light_Cache::Stamp* proof=nullptr,
        const Resolved_Light_Input* input=nullptr);
    // Complete saved-world sky, not live-residency proof. Worker only.
    // Caller must specify a sky-enabled dimension and exclude pending writes.
    Resolved_Light_Result resolve_saved_sky_light(const Key& center,
        Resolved_Sky_Light_Cache::Levels& out, bool has_sky, bool build_on_miss=false,
        Resolved_Light_Read_Stats* stats=nullptr,Resolved_Sky_Light_Cache::Stamp* proof=nullptr,
        const Resolved_Light_Input* input=nullptr);
    // Read-only worker query of committed spatial index. Known procedural
    // records are excluded; legacy/recovery/unknown entries are conservative
    // candidates, not proof of a player edit. No payload read or blocking lock.
    bool collect_visual_candidates(const Key& center,int radius,size_t limit,
        std::vector<Key>& out,uint64_t& revision,int minRadius=-1,int belowExclusive=INT32_MIN);
    bool try_visual_revision(uint64_t revision);
    bool read_visual_batch(const std::vector<Key>& keys,const std::vector<Chunk_Block_Grid*>& grids,
        uint64_t revision,std::vector<Chunk_Residency::Visual_Record>& records,std::vector<uint8_t>& ok);
    // Bit i certifies the exact immutable identity of record i; nullopt is busy.
    std::optional<uint64_t> try_visual_records_mask(std::span<const Chunk_Residency::Visual_Record> records)const;
    Chunk_Residency::Visual_Validation try_visual_records(std::span<const Chunk_Residency::Visual_Record> records)const;

    bool prepare_index();
    // Promotion must not interpret unavailable storage as an empty index.
    // No opening/recovery or file creation on this conservative path.
    bool confirmed_absent(const Key& key);
    // Сбрасывает индекс и данные на диск. Дёргается на выгрузке мира и при
    // выходе; между этими моментами индекс живёт в памяти.
    bool flush();

    size_t get_chunk_count();

private:
    struct Entry {
        uint32_t first_sector = 0;
        uint32_t sector_count = 0;
        uint32_t payload_bytes = 0;
        uint32_t format = 0;
        uint32_t checksum = 0;
        bool checksummed = false;
        bool procedural_cache = false;
        bool recovery_snapshot = false; // admission (revocable within a session)
        bool recovery_encoded = false;  // marker present in the staged payload
        Resolved_Block_Light_Cache::Digest optical_digest{};
        uint64_t optical_tag=0; // registry revision; zero = unknown/unverified
    };

    struct Free_Range {
        uint32_t first_sector = 0;
        uint32_t sector_count = 0;
    };

    static constexpr uint32_t k_sector_size = Checkpoint_Region_Source::header_sector_size;
    static constexpr uint32_t k_header_size = 64;
    static constexpr uint32_t k_legacy_index_entry_size = 32;
    static constexpr uint32_t k_index_entry_size = 56;
    static constexpr uint32_t k_version = 5;
    static constexpr uint32_t k_directory_entry_size = 24;
    static constexpr uint32_t k_page_limit = 512;
    struct Page { uint32_t first = 0, count = 0, crc = 0, stride = k_index_entry_size; };
    using Pages = std::unordered_map<Key, Page, Key_Hash>;
    static Key page_key(const Key& k) {
        const auto floor8 = [](int n) { return n / 8 - (n % 8 < 0); };
        return {floor8(k.x), floor8(k.y), floor8(k.z)};
    }
    static constexpr uint32_t k_header_slot_stride = 256;
    static constexpr uint32_t k_format_raw = 0;
    static constexpr uint32_t k_format_rle = 1;
    // 2 = блоки (RLE или сырые) + разреженные метаданные блоков (ориентация/активность).
    // Пишется ТОЛЬКО для чанков, где метаданные есть; остальные остаются форматами 0/1,
    // так что старые миры читаются как раньше, а мир без метаданных не растёт.
    //   [uint8 кодировка блоков: 0 сырые / 1 RLE] [uint32 длина блоков] [блоки]
    //   [uint32 число записей] [записи: uint16 индекс вокселя, uint8 значение]...
    static constexpr uint32_t k_format_blocks_meta = 2;
    // Новые форматы: id блока — uint16 (2 байта на воксель), без ограничения 256 видов блоков.
    // Старые форматы 0..2 читаются и расширяются; пишутся только новые.
    //   3 — сырые uint16, 4 — RLE uint16 (значение u16 + длина u16),
    //   5 — как 2, но с метаданными; блоки: [uint8 кодировка 0 сырые/1 RLE][uint32 длина][блоки].
    static constexpr uint32_t k_format_raw16 = 3;
    static constexpr uint32_t k_format_rle16 = 4;
    static constexpr uint32_t k_format_blocks_meta16 = 5;
    // Format 6: format-5 blocks/meta followed by a versioned initial-light envelope.
    // Not a complete resident light snapshot. CRC covers the entire record.
    static constexpr uint32_t k_format_initial_sky16 = 6;
    static constexpr uint32_t k_format_resolved_light16 = 7;
    static constexpr uint32_t k_format_resolved_sky16 = 8;

    std::filesystem::path m_path;
    // One file handle per region. In a Rust-enabled build the active handle
    // is opaque; the normal C++ fallback remains ABI-identical.
    class Region_Stream {
    public:
        ~Region_Stream();
        void open(const std::filesystem::path&,std::ios::openmode);
        void close();
        void clear();
        void seekg(std::streamoff,std::ios::seekdir=std::ios::beg);
        void seekp(std::streamoff,std::ios::seekdir=std::ios::beg);
        void read(char*,std::streamsize);
        void write(const char*,std::streamsize);
        void flush();
        bool is_open() const;
        bool good() const;
        explicit operator bool() const {return good();}
    private:
        std::fstream m_cpp;
        void* m_rust=nullptr;
        uint64_t m_pos=0;
        bool m_rust_path=false,m_good=true;
    };
    Region_Stream m_stream;
    std::unordered_map<Key, Entry, Key_Hash> m_index;
    // После публикации индекс меняется только короткой операцией под этим замком.
    // Дисковый mutex никогда не захватывается читателем cached_presence.
    mutable std::shared_mutex m_index_mutex;
    std::atomic<bool> m_index_ready{false};
    Pages m_pages;
    std::unordered_map<Key, std::vector<Key>, Key_Hash> m_groups;
    std::unordered_set<Key, Key_Hash> m_dirty_pages;
    // A failed header sync leaves a potentially published alternate snapshot.
    std::vector<Free_Range> m_uncertain_ranges;
    std::vector<Free_Range> m_free_list;
    // Старые payload-диапазоны нельзя переиспользовать, пока новый индекс не закреплён
    // заголовком на диске: при аварийном завершении старый индекс должен остаться читаемым.
    std::vector<Free_Range> m_retired_data_ranges;
    // Only extents exclusive to the previous committed snapshot. Shared extents
    // remain owned by m_index. Do not recycle until the alternate slot commits.
    std::vector<Free_Range> m_backup_ranges;
    uint64_t m_generation = 0;
    unsigned m_header_slot = 0;
    uint32_t m_next_sector = 0;       // первый сектор за концом занятых данных
    std::atomic<bool> m_index_dirty{false};
    // Где лежит активный индекс (0 / 0 — индекса нет). После commit он
    // становится резервным и освобождается только при следующем commit.
    uint32_t m_index_first_sector = 0;
    uint32_t m_index_sector_count = 0;
    // Слабая ссылка: даже при ошибке или исключении освобождение снимка
    // не ждёт m_mutex. В каждый момент времени допускается один автосейв.
    std::weak_ptr<const uint32_t> m_checkpoint_sector_limit;
    bool capture_checkpoint_locked(Checkpoint_Region_Source& source);
    bool m_open = false;
    std::mutex m_mutex;

    // Буферы переиспользуются между вызовами, чтобы сохранение чанка не
    // аллоцировало по 32 КБ каждый раз.
    std::vector<uint8_t> m_scratch_compress;
    std::vector<uint8_t> m_scratch_read;
    // Плоский (распакованный) вид чанка: на диске формат прежний, а в памяти чанк палитровый.
    std::vector<Block_ID> m_scratch_flat;

    bool read_locked(const Key& key, Chunk_Block_Grid& blocks, bool require_recovery = false,
        Resolved_Block_Light_Cache::Snapshot* resolved = nullptr, bool strict_optics = false,
        Resolved_Sky_Light_Cache::Snapshot* resolved_sky = nullptr);
    bool probe_recovery_marker_locked(const Entry& entry);
    enum class Write_Provenance { Potentially_Authored, Procedural, Preserve };
    bool write_locked(const Key& key, const Chunk_Block_Grid& blocks, bool compare_existing = false, bool recovery = false,
        Resolved_Block_Light_Cache::Snapshot resolved = {}, Resolved_Sky_Light_Cache::Snapshot resolved_sky = {},
        Write_Provenance provenance=Write_Provenance::Potentially_Authored);
    bool flush_locked();
    bool open_locked();
    bool create_empty_locked();
    bool read_header_locked();
    bool write_header_locked(uint64_t index_offset, uint32_t index_count,
                             uint64_t generation, unsigned slot, uint32_t index_crc);
    bool sync_locked();
    bool read_index_locked(uint64_t index_offset, uint32_t index_count,
                           uint32_t version, uint32_t index_crc);

    uint32_t allocate_sectors_locked(uint32_t sector_count);
    void release_sectors_locked(uint32_t first_sector, uint32_t sector_count);

    // RLE-кодирование и декодирование — шаблоны по ширине значения (см. Region_File.cpp).
};

#endif // OPTICRAFT_REGION_FILE_H
