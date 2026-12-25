#include "utils/profiling/Save_Phase_Trace.h"
#include "world/lighting/Local_Block_Light_Cache.h"
#include "utils/configs/Config_World.h"
#include "world/storage/Region_File.h"
#include "world/storage/Packed_Block_Rle.h"
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
#include "world/storage/Rust_Chunk_Storage.h"
#include <cstdio>
#endif

#include "utils/logging/Logger.h"

#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <array>
#include <limits>
#include "world/storage/Durable_File.h"
#include "world/storage/Checkpoint_Integrity.h" // bundled XXH3-128
#include "world/lighting/Light_Optical_Digest.h"

Resolved_Block_Light_Cache::Digest Resolved_Block_Light_Cache::opaque_zero_digest() noexcept {
    return Light_Optical_Digest::opaque_zero();
}

bool Resolved_Block_Light_Cache::fingerprint(const Chunk_Block_Grid& blocks,std::span<const bool> transparent,
                        std::span<const uint8_t> emission,Digest& out){
    return Light_Optical_Digest::fingerprint(blocks,transparent,emission,out);
}

namespace {
    // Block_Registry is immutable after singleton construction. Bind index digests
    // to the entire optical table (including holes), not just its size.
    uint64_t optical_registry_tag() {
        static const uint64_t tag=[] {
            const auto& r=Block_Registry::get_instance();
            std::vector<uint8_t> optics(r.id_capacity());
            for(size_t i=0;i<optics.size();++i)optics[i]=r.is_known(static_cast<Block_ID>(i))
                ? uint8_t((uint8_t(r.sky_transparent_table()[i])<<4)|r.light_emission_table()[i]) : 255;
            const auto hash=XXH3_64bits(optics.data(),optics.size());
            return hash?hash:uint64_t(1);
        }();
        return tag;
    }
    bool indexed_optics(const Chunk_Block_Grid& blocks,Resolved_Block_Light_Cache::Digest& out) {
        const auto& r=Block_Registry::get_instance();
        if(blocks.any_used_block([&](Block_ID id){return !r.is_known(id);}))return false;
        return Resolved_Block_Light_Cache::fingerprint(blocks,
            {r.sky_transparent_table(),r.id_capacity()},{r.light_emission_table(),r.id_capacity()},out);
    }
    std::mutex g_registry_mutex;
    // Сильные ссылки, а не weak: World_File копируется по значению и может на
    // мгновение остаться единственным владельцем. С weak_ptr объект в этот момент
    // умер бы, и следующий вызов заново открывал бы файл и перечитывал индекс.
    std::unordered_map<std::string, std::shared_ptr<Region_File>> g_registry;

#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    bool rust_storage_enabled() noexcept {
        static const bool enabled=[]{
            const char* v=std::getenv("OPTICRAFT_REGION_RUST_STORAGE");
            const bool selected=!v||v[0]!='0';
            if(selected)std::fputs("[Region_File] Rust Chunk_Storage codec enabled\n",stderr);
            return selected;
        }();
        return enabled;
    }
    template<class Range>
    constexpr void check_rust_range_layout() {
        static_assert(sizeof(Range)==8 && alignof(Range)==alignof(uint32_t));
        static_assert(offsetof(Range,first_sector)==0 && offsetof(Range,sector_count)==4);
    }
    template<class Range>
    bool rust_rebuild_free(std::vector<Range>& used,std::vector<Range>& free,uint32_t& next) {
        check_rust_range_layout<Range>();
        free.resize(used.size());
        Oc_Chunk_Storage_Free_Built result{};
        if(!oc_chunk_storage_build_free(used.data(),used.size(),free.data(),free.size(),&result)){
            free.clear();return false;
        }
        free.resize(result.len);next=result.next;return true;
    }
#endif
    // CRC-32/ISO-HDLC. A checksum detects accidental corruption, not malicious edits.
    uint32_t crc32(const uint8_t* data, size_t size, uint32_t previous = 0) {
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        uint32_t checked=0;
        if(rust_storage_enabled()&&oc_chunk_storage_crc32(data,size,previous,&checked))return checked;
#endif
        static constexpr auto table = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < t.size(); ++i) {
                uint32_t c = i;
                for (int bit = 0; bit < 8; ++bit) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
                t[i] = c;
            }
            return t;
        }();
        uint32_t c = ~previous;
        for (size_t i = 0; i < size; ++i) c = (c >> 8) ^ table[(c ^ data[i]) & 255u];
        return c ^ 0xffffffffu;
    }
    constexpr uint32_t checksum_flag = 0x80000000u;
    constexpr uint32_t procedural_flag = 0x40000000u;
    // Format 5 readers already ignore bytes following the metadata array.
    // Keep the marker inside the payload CRC and the legacy maximum size.
    constexpr std::array<uint8_t,16> recovery_marker{
        'O','P','C','R','-','G','P','U','-','R','E','C',1,0xA7,0x5C,0xD2};
    constexpr size_t max_payload_bytes = Chunk_Block_Grid::voxel_count * 5ull + 9;

    void write_u32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, sizeof(v)); }
    void write_i32(uint8_t* p, int32_t v) { std::memcpy(p, &v, sizeof(v)); }
    void write_u64(uint8_t* p, uint64_t v) { std::memcpy(p, &v, sizeof(v)); }
    uint32_t read_u32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, sizeof(v)); return v; }
    int32_t read_i32(const uint8_t* p) { int32_t v; std::memcpy(&v, p, sizeof(v)); return v; }
    uint64_t read_u64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, sizeof(v)); return v; }
}

std::shared_ptr<Region_File> Region_File::get(const std::filesystem::path& path,
                                              const std::filesystem::path& legacy_path) {
    if (path.empty()) return {};
    const std::string path_key = path.string();
    std::lock_guard<std::mutex> lock(g_registry_mutex);

    // Нормальный путь уже каноничен для реестра. Не нормализуем его
    // повторно при каждом чтении чанка; проверяем алиас только на промахе.
    if (const auto it = g_registry.find(path_key); it != g_registry.end()) return it->second;
    const auto key = path.lexically_normal().string();
    if (key != path_key) {
        if (const auto it = g_registry.find(key); it != g_registry.end()) return it->second;
    }

    // Миграция имён выполняется один раз, под тем же замком, что и checkpoint.
    // Не создаём пустой новый region, если старое сохранение недоступно.
    if (!legacy_path.empty() && legacy_path != path) {
        namespace fs = std::filesystem;
        const auto inspect = [](const fs::path& p, bool& present) {
            std::error_code ec;
            const auto status = fs::symlink_status(p, ec);
            if (ec == std::errc::no_such_file_or_directory) { present = false; return true; }
            if (ec) return false;
            present = fs::exists(status);
            return !present || fs::is_regular_file(status);
        };
        bool old_exists = false, new_exists = false;
        if (!inspect(legacy_path, old_exists) || !inspect(path, new_exists) ||
            (old_exists && new_exists) || g_registry.contains(legacy_path.lexically_normal().string())) {
            LOG_ERROR("Region_File: unsafe dimension migration: " + legacy_path.string() + " -> " + path.string());
            return {};
        }
        if (old_exists) {
            // Оба имени в одном каталоге; перенос не декодирует и не меняет данные.
            // World_Checkpoint держит эксклюзивный lock мира между процессами.
            std::error_code ec;
            fs::rename(legacy_path, path, ec);
            if (ec) {
                LOG_ERROR("Region_File: dimension rename failed: " + ec.message());
                return {};
            }
            new_exists = true;
        }
        // В том числе повтор после неудачного fsync при предыдущем переносе.
        if (new_exists && !Durable_File::sync_parent(path)) return {};
    }

    auto created = std::make_shared<Region_File>(path);
    g_registry[key] = created;
    return created;
}

void Region_File::forget_under(const std::filesystem::path& directory) {
    const auto prefix = directory.lexically_normal();
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (auto it = g_registry.begin(); it != g_registry.end();) {
        const auto path = std::filesystem::path(it->first).lexically_normal();
        const auto mismatch = std::mismatch(prefix.begin(), prefix.end(), path.begin(), path.end());
        if (mismatch.first == prefix.end()) it = g_registry.erase(it);
        else ++it;
    }
}

bool Region_File::checkpoint_under(const std::filesystem::path& directory, const std::function<bool()>& copy,bool* busy) {
    Save_Phase_Trace::Timer saveTrace("org_save_region_lock_phase");
    const auto prefix = directory.lexically_normal();
    if(busy)*busy=false;
    std::unique_lock registry_lock(g_registry_mutex,std::defer_lock);
    if(busy){if(!registry_lock.try_lock()){*busy=true;return false;}}
    else registry_lock.lock();
    saveTrace.mark(1);
    std::vector<std::unique_lock<std::mutex>> locks;
    for (const auto& [key, file] : g_registry) {
        const auto path = std::filesystem::path(key).lexically_normal();
        if (std::mismatch(prefix.begin(), prefix.end(), path.begin(), path.end()).first != prefix.end()) continue;
        if(busy){
            locks.emplace_back(file->m_mutex,std::try_to_lock);
            if(!locks.back().owns_lock()||file->m_index_dirty.load(std::memory_order_acquire)){
                *busy=true;return false;
            }
        }else locks.emplace_back(file->m_mutex);
        // Opportunistic path got a clean index under its lock: no fsync.
        if (!file->flush_locked()) return false;
    }
    saveTrace.mark(2,locks.size());
    const bool copied=copy();
    saveTrace.mark(3,copied);
    return copied;
}

bool Region_File::capture_checkpoint_under(const std::filesystem::path& directory,
    const std::function<bool(Checkpoint_Region_Sources)>& capture,bool* busy) {
    return checkpoint_under(directory, [&] {
        Save_Phase_Trace::Timer saveTrace("org_save_region_pin_phase");
        namespace fs = std::filesystem;
        Checkpoint_Region_Sources regions;
        std::error_code ec;
        fs::recursive_directory_iterator it(directory, ec), end;
        if (ec) return false;
        for (; it != end; it.increment(ec)) {
            if (ec) return false;
            if (it->path().extension() == ".tmp") {
                it.disable_recursion_pending();
                continue;
            }
            if (it->path().extension() != ".region") continue;
            if (!fs::is_regular_file(it->symlink_status(ec)) || ec) return false;
            const auto path = it->path().lexically_normal();
            const auto key = path.string();
            auto entry = g_registry.find(key);
            if (entry == g_registry.end()) {
                // Ещё не открытое измерение тоже может начать получать записи
                // после снятия барьера. Регистрируем объект без загрузки индекса.
                entry = g_registry.emplace(key, std::make_shared<Region_File>(path)).first;
            }
            auto& source = regions[path.lexically_relative(directory.lexically_normal())];
            if (!entry->second->capture_checkpoint_locked(source)) return false;
        }
        saveTrace.mark(1,regions.size());
        const bool captured=!ec&&capture(std::move(regions));
        saveTrace.mark(2,captured);
        return captured;
    },busy);
}

bool Region_File::capture_checkpoint_locked(Checkpoint_Region_Source& source) {
    if (!m_checkpoint_sector_limit.expired()) return false;
    source.stream.open(m_path, std::ios::binary | std::ios::ate);
    const auto length = source.stream.tellg();
    if (length < 0) return false;
    source.size = static_cast<uint64_t>(length);
    const uint64_t limit = (source.size + k_sector_size - 1) / k_sector_size;
    if (limit > UINT32_MAX) return false;
    const auto prefix_size = std::min<uint64_t>(source.size, source.header.size());
    if (!source.stream.seekg(0) ||
        !source.stream.read(source.header.data(), static_cast<std::streamsize>(prefix_size))) return false;
    source.sector_limit = std::make_shared<const uint32_t>(static_cast<uint32_t>(limit));
    m_checkpoint_sector_limit = source.sector_limit;
    return true;
}

void Region_File::flush_all() {
    std::vector<std::shared_ptr<Region_File>> alive;
    {
        std::lock_guard<std::mutex> lock(g_registry_mutex);
        alive.reserve(g_registry.size());
        for (auto& [key, file] : g_registry) alive.push_back(file);
    }
    for (auto& file : alive) file->flush();
}

Region_File::Region_Stream::~Region_Stream(){close();}
void Region_File::Region_Stream::open(const std::filesystem::path& p,std::ios::openmode mode){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()&&mode==(std::ios::binary|std::ios::in|std::ios::out)){
        m_rust_path=true;m_pos=0;
#ifdef _WIN32
        const auto bytes=p.u8string();
#else
        const auto& bytes=p.native();
#endif
        m_rust=oc_chunk_storage_open_file(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size());
        m_good=m_rust!=nullptr;return;
    }
#endif
    m_rust_path=false;m_cpp.open(p,mode);
}
void Region_File::Region_Stream::close(){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(m_rust_path){
        if(m_rust)oc_chunk_storage_close_file(m_rust);
        m_rust=nullptr;m_pos=0;m_good=true;return;
    }
#endif
    if(m_cpp.is_open())m_cpp.close();
}
void Region_File::Region_Stream::clear(){
    if(m_rust_path)m_good=true;else m_cpp.clear();
}
void Region_File::Region_Stream::seekg(std::streamoff offset,std::ios::seekdir dir){
    if(m_rust_path){
        if(!m_good||!m_rust||dir!=std::ios::beg||offset<0){m_good=false;return;}
        m_pos=static_cast<uint64_t>(offset);return;
    }
    m_cpp.seekg(offset,dir);
}
void Region_File::Region_Stream::seekp(std::streamoff offset,std::ios::seekdir dir){
    if(m_rust_path){seekg(offset,dir);return;}m_cpp.seekp(offset,dir);
}
void Region_File::Region_Stream::read(char* out,std::streamsize size){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(m_rust_path){
        if(!m_good||!m_rust||size<0||!oc_chunk_storage_read_at(m_rust,m_pos,reinterpret_cast<uint8_t*>(out),static_cast<size_t>(size))){
            m_good=false;return;
        }
        m_pos+=static_cast<uint64_t>(size);return;
    }
#endif
    m_cpp.read(out,size);
}
void Region_File::Region_Stream::write(const char* data,std::streamsize size){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(m_rust_path){
        if(!m_good||!m_rust||size<0||!oc_chunk_storage_write_at(m_rust,m_pos,reinterpret_cast<const uint8_t*>(data),static_cast<size_t>(size))){
            m_good=false;return;
        }
        m_pos+=static_cast<uint64_t>(size);return;
    }
#endif
    m_cpp.write(data,size);
}
void Region_File::Region_Stream::flush(){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(m_rust_path){
        // Unbuffered data: fsync the exact open handle, not a second open of the path.
        if(!m_good||!m_rust||!oc_chunk_storage_sync_file(m_rust))m_good=false;
        return;
    }
#endif
    m_cpp.flush();
}
bool Region_File::Region_Stream::is_open()const{return m_rust_path?m_rust!=nullptr:m_cpp.is_open();}
bool Region_File::Region_Stream::good()const{return m_rust_path?m_good:m_cpp.good();}

Region_File::Region_File(std::filesystem::path path)
    : m_path(std::move(path))
{}

Region_File::~Region_File() {
    try { flush(); } catch (...) {} // explicit drain/checkpoint reports errors
}

// ---------------------------------------------------------------------------
//  Сжатие
// ---------------------------------------------------------------------------
namespace {
    // RLE: (значение шириной sizeof(T), uint16 длина серии). Данные чанка почти всегда состоят
    // из длинных однородных полос — чанк чистого воздуха ужимается до нескольких байт.
    template <typename T>
    void compress_rle(const T* source, size_t count, std::vector<uint8_t>& out) {
        out.clear();
        out.reserve(count * sizeof(T) / 8 + 16);
        size_t i = 0;
        while (i < count) {
            const T value = source[i];
            size_t run = 1;
            // Длина серии ограничена 65535, чтобы влезть в uint16.
            while (i + run < count && source[i + run] == value && run < 0xFFFFu) {
                ++run;
            }
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
            out.insert(out.end(), bytes, bytes + sizeof(T));
            out.push_back(static_cast<uint8_t>(run & 0xFFu));
            out.push_back(static_cast<uint8_t>((run >> 8) & 0xFFu));
            i += run;
        }
    }

    template <typename T>
    bool decompress_rle(const uint8_t* source, size_t source_size, T* destination, size_t destination_count) {
        constexpr size_t k_entry = sizeof(T) + 2;
        size_t written = 0;
        size_t i = 0;
        while (i + k_entry <= source_size) {
            T value{};
            std::memcpy(&value, source + i, sizeof(T));
            const size_t run = static_cast<size_t>(source[i + sizeof(T)]) |
                               (static_cast<size_t>(source[i + sizeof(T) + 1]) << 8);
            i += k_entry;
            if (run == 0 || written + run > destination_count) return false;
            std::fill_n(destination + written, run, value);
            written += run;
        }
        return i == source_size && written == destination_count;
    }
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
//  Открытие / заголовок / индекс
// ---------------------------------------------------------------------------
bool Region_File::create_empty_locked() {
    std::error_code error;
    const auto directory = m_path.parent_path();
    if (!directory.empty()) {
        std::filesystem::create_directories(directory, error);
        if (error) {
            LOG_ERROR("Region_File: cannot create directory " + directory.string() +
                      ": " + error.message());
            return false;
        }
    }

#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
#ifdef _WIN32
        const auto bytes=m_path.u8string();
#else
        const auto& bytes=m_path.native();
#endif
        if(!oc_chunk_storage_create_file(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size())){
            LOG_ERROR("Region_File: cannot create " + m_path.string());return false;
        }
    }else
#endif
    {
        std::ofstream create(m_path, std::ios::binary | std::ios::app);
        if (!create) {
            LOG_ERROR("Region_File: cannot create " + m_path.string());
            return false;
        }
    }

    m_stream.open(m_path, std::ios::binary | std::ios::in | std::ios::out);
    if (!m_stream) {
        LOG_ERROR("Region_File: cannot open " + m_path.string());
        return false;
    }

    m_index.clear();
    m_free_list.clear();
    // Сектор 0 занят двумя слотами заголовка.
    m_next_sector = 1;

    // Индекс пуст, но заголовок должен быть валидным сразу.
    if (!write_header_locked(static_cast<uint64_t>(m_next_sector) * k_sector_size, 0, 1, 0, 0)) {
        m_stream.close(); m_stream.clear();
        return false;
    }
    if (!sync_locked()) { m_stream.close(); m_stream.clear(); return false; }
    bool parent_synced=false;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
#ifdef _WIN32
        const auto bytes=m_path.u8string();
#else
        const auto& bytes=m_path.native();
#endif
        parent_synced=oc_chunk_storage_sync_parent(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size());
    }else
#endif
    parent_synced=Durable_File::sync_parent(m_path);
    if(!parent_synced){m_stream.close();m_stream.clear();return false;}
    m_generation = 1;
    m_header_slot = 0;
    m_open = true;
    m_index_ready.store(true, std::memory_order_release);
    return true;
}

bool Region_File::sync_locked() {
    m_stream.flush();
    if (!m_stream) { m_stream.clear(); return false; }
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled())return true; // Region_Stream::flush synced the actual Rust handle.
#endif
    return Durable_File::sync(m_path);
}

bool Region_File::read_header_locked() {
    struct Snapshot {
        bool valid = false;
        uint64_t generation = 0;
        uint32_t first = 0, count = 0;
        decltype(m_index) entries;
        Pages pages;
        std::vector<Free_Range> ranges;
    } snapshots[2];
    unsigned observed = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        uint8_t header[k_header_size]{};
        m_stream.clear();
        m_stream.seekg(slot * k_header_slot_stride, std::ios::beg);
        m_stream.read(reinterpret_cast<char*>(header), k_header_size);
        if (!m_stream || std::memcmp(header, "OPCR", 4) != 0) continue;
        ++observed;
        uint32_t version=0,index_count=0,index_crc=0;
        uint64_t index_offset=0,generation=0;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        static_assert(k_version==5 && k_header_size==64);
        if(rust_storage_enabled()){
            Oc_Chunk_Storage_Header decoded{};
            if(!oc_chunk_storage_parse_header(header,sizeof(header),slot,k_sector_size,
                 Config::chunk_size,Config::chunk_height,&decoded))continue;
            version=decoded.version;index_count=decoded.index_count;index_crc=decoded.index_crc;
            index_offset=decoded.index_offset;generation=decoded.generation;
        }else
#endif
        {
            version=read_u32(header+4);
            const bool checked=version==2||version==3||version==4||version==k_version;
            if ((!checked && (version != 1 || slot != 0)) || read_u32(header + 8) != k_sector_size) continue;
            if (checked && (read_u32(header + 48) != crc32(header, 48) || !read_u64(header + 36))) continue;
            if (read_u32(header + 24) != Config::chunk_size || read_u32(header + 28) != Config::chunk_height ||
                read_u32(header + 32) != Config::chunk_size) continue;
            index_offset=read_u64(header+12);index_count=read_u32(header+20);
            index_crc=read_u32(header+44);generation=checked?read_u64(header+36):0;
        }
        if (!read_index_locked(index_offset,index_count,version,index_crc)) continue;
        auto& snap = snapshots[slot];
        snap.valid = true;
        snap.generation = generation;
        snap.first = m_index_first_sector;
        snap.count = m_index_sector_count;
        snap.entries = std::move(m_index);
        snap.pages = std::move(m_pages);
        for (const auto& [key, page] : snap.pages) snap.ranges.push_back({page.first, (page.count * page.stride + k_sector_size - 1) / k_sector_size});
        if (snap.count) snap.ranges.push_back({snap.first, snap.count});
        for (const auto& [key, entry] : snap.entries) snap.ranges.push_back({entry.first_sector, entry.sector_count});
    }
    m_stream.clear();
    if (!snapshots[0].valid && !snapshots[1].valid) return false;
    const unsigned selected = !snapshots[0].valid || (snapshots[1].valid && snapshots[1].generation > snapshots[0].generation) ? 1 : 0;
    auto& current = snapshots[selected];
    auto& previous = snapshots[1 - selected];
    if (!previous.valid && (observed > 1 || current.generation > 1)) {
        LOG_WARN("Region_File: only one valid commit header; using generation " + std::to_string(current.generation) + " in " + m_path.string());
    }
    const auto less = [](const Free_Range& a, const Free_Range& b) {
        return a.first_sector != b.first_sector ? a.first_sector < b.first_sector : a.sector_count < b.sector_count;
    };
    std::sort(current.ranges.begin(), current.ranges.end(), less);
    m_backup_ranges.clear();
    if (previous.valid) {
        // Shared extents are identical. A partial overlap is not generated by this
        // allocator; reject rather than freeing a possibly live sector later.
        for (const auto& range : previous.ranges) {
            if (std::binary_search(current.ranges.begin(), current.ranges.end(), range, less)) continue;
            m_backup_ranges.push_back(range);
        }
    }
    auto used = current.ranges;
    used.insert(used.end(), m_backup_ranges.begin(), m_backup_ranges.end());
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
        if(!rust_rebuild_free(used,m_free_list,m_next_sector))return false;
    }else
#endif
    {
        std::sort(used.begin(), used.end(), less);
        m_free_list.clear();
        uint32_t cursor = 1;
        for (const auto& range : used) {
            if (range.first_sector < cursor) return false;
            if (range.first_sector > cursor) m_free_list.push_back({cursor, range.first_sector - cursor});
            cursor = range.first_sector + range.sector_count;
        }
        m_next_sector = cursor;
    }
    m_index = std::move(current.entries);
    // Only inspect the selected commit. Older roots must never grant admission.
    // The full payload CRC is intentionally deferred to the background reader.
    std::vector<Entry*> recovery_candidates;
    for (auto& [key, entry] : m_index) {
        if (entry.checksummed && entry.format == k_format_blocks_meta16)
            recovery_candidates.push_back(&entry);
    }
    std::sort(recovery_candidates.begin(), recovery_candidates.end(),
        [](const Entry* a,const Entry* b){return a->first_sector<b->first_sector;});
    for (auto* entry : recovery_candidates) {
        entry->recovery_encoded = probe_recovery_marker_locked(*entry);
        entry->recovery_snapshot = entry->recovery_encoded;
    }
    m_stream.clear();
    m_pages = std::move(current.pages);
    m_groups.clear();
    m_dirty_pages.clear();
    for (const auto& [key, entry] : m_index) m_groups[page_key(key)].push_back(key);
    for (const auto& [key, group] : m_groups) {
        const auto page=m_pages.find(key);
        if(page==m_pages.end()||page->second.stride!=k_index_entry_size)m_dirty_pages.insert(key);
    }
    m_index_first_sector = current.first;
    m_index_sector_count = current.count;
    m_header_slot = selected;
    m_generation = current.generation;
    return true;
}

bool Region_File::write_header_locked(uint64_t index_offset, uint32_t index_count,
                                     uint64_t generation, unsigned slot, uint32_t index_crc) {
    uint8_t header[k_header_size]{};
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
        const Oc_Chunk_Storage_Header fields{index_offset,generation,index_count,index_crc,k_version};
        if(!oc_chunk_storage_write_header(&fields,k_sector_size,Config::chunk_size,Config::chunk_height,
             header,sizeof(header)))return false;
    }else
#endif
    {
        std::memcpy(header, "OPCR", 4);
        write_u32(header + 4, k_version);
        write_u32(header + 8, k_sector_size);
        write_u64(header + 12, index_offset);
        write_u32(header + 20, index_count);
        write_u32(header + 24, static_cast<uint32_t>(Config::chunk_size));
        write_u32(header + 28, static_cast<uint32_t>(Config::chunk_height));
        write_u32(header + 32, static_cast<uint32_t>(Config::chunk_size));
        write_u64(header + 36, generation);
        write_u32(header + 44, index_crc);
        write_u32(header + 48, crc32(header, 48));
    }
    m_stream.seekp(slot * k_header_slot_stride, std::ios::beg);
    m_stream.write(reinterpret_cast<const char*>(header), k_header_size);
    return static_cast<bool>(m_stream);
}

bool Region_File::read_index_locked(uint64_t index_offset, uint32_t index_count, uint32_t version, uint32_t index_crc) {
    m_index.clear();
    m_pages.clear();
    m_free_list.clear();
    m_index_first_sector = m_index_sector_count = 0;
    const bool checked = version >= 2;
    std::error_code size_error;
    const uint64_t file_size = std::filesystem::file_size(m_path, size_error);
    if (size_error || (checked && !index_count && index_crc)) return false;
    std::vector<Free_Range> used;
    const auto read_table = [&](uint64_t offset, uint32_t count, uint32_t stride,
                                bool check_crc, uint32_t expected, std::vector<uint8_t>& out) {
        if (!count) { out.clear(); return !check_crc || expected == 0; }
        uint64_t bytes=0;
        uint32_t first=0,sectors=0;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            Oc_Chunk_Storage_Table_Range range{};
            constexpr uint64_t max_bytes=std::min<uint64_t>(std::numeric_limits<size_t>::max(),
                std::numeric_limits<std::streamsize>::max());
            if(!oc_chunk_storage_table_range(offset,count,stride,k_sector_size,file_size,max_bytes,&range))return false;
            bytes=range.bytes;first=range.first;sectors=range.count;
        }else
#endif
        {
            bytes=uint64_t(count)*stride;
            if (offset < k_sector_size || offset % k_sector_size || offset > file_size ||
                bytes > file_size - offset || offset / k_sector_size > UINT32_MAX ||
                (offset + bytes + k_sector_size - 1) / k_sector_size > UINT32_MAX ||
                bytes > std::numeric_limits<size_t>::max() || bytes > uint64_t(std::numeric_limits<std::streamsize>::max())) return false;
            first=static_cast<uint32_t>(offset/k_sector_size);
            sectors=static_cast<uint32_t>((bytes+k_sector_size-1)/k_sector_size);
        }
        out.resize(static_cast<size_t>(bytes));
        m_stream.clear();
        m_stream.seekg(static_cast<std::streamoff>(offset));
        m_stream.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(bytes));
        if (!m_stream || (check_crc && crc32(out.data(), out.size()) != expected)) return false;
        used.push_back({first,sectors});
        return true;
    };
    const uint32_t entry_stride=version>=4?k_index_entry_size:k_legacy_index_entry_size;
    const auto parse_entries = [&](const std::vector<uint8_t>& table, const Key* group) {
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            static_assert(k_index_entry_size==56 && k_legacy_index_entry_size==32 && k_page_limit==512);
            constexpr std::array<uint64_t,9> limits{
                max_payload_bytes,max_payload_bytes,max_payload_bytes,max_payload_bytes,max_payload_bytes,max_payload_bytes,
                max_payload_bytes+Initial_Sky_Cache::max_bytes,
                max_payload_bytes+4+Initial_Sky_Cache::max_bytes+Resolved_Block_Light_Cache::max_bytes,
                max_payload_bytes+8+Initial_Sky_Cache::max_bytes+Resolved_Block_Light_Cache::max_bytes+Resolved_Sky_Light_Cache::max_bytes};
            const std::array<int32_t,3> coord=group?std::array<int32_t,3>{group->x,group->y,group->z}:std::array<int32_t,3>{};
            std::array<Oc_Chunk_Storage_Entry_Row,k_page_limit> rows{};
            for(size_t i=0;i<table.size();){
                const size_t count=std::min<size_t>((table.size()-i)/entry_stride,rows.size());
                if(!count||!oc_chunk_storage_parse_entries(table.data()+i,count*entry_stride,version,k_sector_size,file_size,
                    limits.data(),group?coord.data():nullptr,rows.data(),count))return false;
                for(size_t j=0;j<count;++j){
                    const auto& row=rows[j];Entry entry;
                    entry.first_sector=row.first;entry.sector_count=row.sectors;entry.payload_bytes=row.payload;
                    entry.format=row.format;entry.checksum=row.checksum;entry.checksummed=(row.flags&1)!=0;
                    entry.procedural_cache=(row.flags&2)!=0;
                    entry.optical_digest={row.optical_low,row.optical_high};entry.optical_tag=row.optical_tag;
                    if(!m_index.emplace(Key{row.x,row.y,row.z},entry).second)return false;
                    used.push_back({row.first,row.sectors});
                }
                i+=count*entry_stride;
            }
            return true;
        }
#endif
        for (size_t i = 0; i < table.size(); i += entry_stride) {
            const uint8_t* p = table.data() + i;
            Key key{read_i32(p), read_i32(p+4), read_i32(p+8)};
            if (group && !(page_key(key) == *group)) return false;
            Entry entry;
            entry.first_sector = read_u32(p+12);
            entry.sector_count = read_u32(p+16);
            entry.payload_bytes = read_u32(p+20);
            entry.format = read_u32(p+24);
            entry.checksummed = checked && (entry.format & checksum_flag);
            if (entry.checksummed) {
                entry.procedural_cache=version>=5&&(entry.format&procedural_flag);
                entry.format &= ~(checksum_flag|(version>=5?procedural_flag:0u));
                entry.checksum = read_u32(p+28);
            }
            if(version>=4&&entry.checksummed){
                entry.optical_digest={read_u64(p+32),read_u64(p+40)};
                entry.optical_tag=read_u64(p+48);
            }
            const uint64_t start = uint64_t(entry.first_sector) * k_sector_size;
            constexpr uint64_t max_payload = max_payload_bytes;
            if (!entry.first_sector || !entry.sector_count || !entry.payload_bytes ||
                entry.format > k_format_resolved_sky16 || entry.payload_bytes > max_payload +
                    (entry.format==k_format_resolved_sky16?8+Initial_Sky_Cache::max_bytes+Resolved_Block_Light_Cache::max_bytes+Resolved_Sky_Light_Cache::max_bytes:
                     entry.format==k_format_resolved_light16?4+Initial_Sky_Cache::max_bytes+Resolved_Block_Light_Cache::max_bytes:
                     entry.format==k_format_initial_sky16?Initial_Sky_Cache::max_bytes:0) ||
                (entry.format>=k_format_initial_sky16&&!entry.checksummed) ||
                uint64_t(entry.first_sector) + entry.sector_count > UINT32_MAX ||
                entry.sector_count != (uint64_t(entry.payload_bytes) + k_sector_size - 1) / k_sector_size ||
                start > file_size || entry.payload_bytes > file_size - start ||
                !m_index.emplace(key, entry).second) return false;
            used.push_back({entry.first_sector, entry.sector_count});
        }
        return true;
    };
    std::vector<uint8_t> root;
    const uint32_t stride = version >= 3 ? k_directory_entry_size : entry_stride;
    if (!read_table(index_offset, index_count, stride, checked, index_crc, root)) return false;
    if (index_count) { m_index_first_sector = used.back().first_sector; m_index_sector_count = used.back().sector_count; }
    if (version >= 3) {
        std::vector<uint8_t> local;
        const auto read_page=[&](const Key& key,const Page& page){
            return page.count && page.count<=k_page_limit && m_pages.emplace(key,page).second &&
                read_table(uint64_t(page.first)*k_sector_size,page.count,entry_stride,true,page.crc,local) &&
                parse_entries(local,&key);
        };
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        static_assert(k_directory_entry_size==24 && k_page_limit==512);
        if(rust_storage_enabled()){
            std::vector<Oc_Chunk_Storage_Directory_Row> rows(index_count);
            if(!oc_chunk_storage_parse_directory(root.data(),root.size(),rows.data(),rows.size()))return false;
            for(const auto& r:rows)
                if(!read_page({r.x,r.y,r.z},{r.first,r.count,r.crc,entry_stride}))return false;
        }else
#endif
        for (size_t i=0;i<root.size();i+=stride) {
            const auto* p=root.data()+i;
            if(!read_page({read_i32(p),read_i32(p+4),read_i32(p+8)},
                          {read_u32(p+12),read_u32(p+16),read_u32(p+20),entry_stride}))return false;
        }

    } else if (!parse_entries(root, nullptr)) return false;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled())return rust_rebuild_free(used,m_free_list,m_next_sector);
#endif
    std::sort(used.begin(), used.end(), [](const Free_Range& a, const Free_Range& b) { return a.first_sector < b.first_sector; });
    uint32_t cursor = 1;
    for (const auto& range : used) {
        if (range.first_sector < cursor) return false;
        if (range.first_sector > cursor) m_free_list.push_back({cursor, range.first_sector - cursor});
        cursor = range.first_sector + range.sector_count;
    }
    m_next_sector = cursor;
    return true;
}

bool Region_File::probe_recovery_marker_locked(const Entry& entry) {
    if (!entry.checksummed || entry.format != k_format_blocks_meta16 ||
        entry.payload_bytes < 9 + recovery_marker.size()) return false;
    const uint64_t base = uint64_t(entry.first_sector) * k_sector_size;
    const auto read_at = [&](uint64_t offset, uint8_t* out, size_t size) {
        m_stream.clear();
        m_stream.seekg(static_cast<std::streamoff>(base + offset));
        m_stream.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size));
        return bool(m_stream);
    };
    std::array<uint8_t,recovery_marker.size()> tail{};
    if (!read_at(entry.payload_bytes - tail.size(), tail.data(), tail.size()) || tail != recovery_marker)
        return false;
    uint8_t prefix[5]{}, count[4]{};
    if (!read_at(0,prefix,sizeof(prefix)) || prefix[0]>1) return false;
    const uint64_t offset = 5ull + read_u32(prefix+1);
    if (offset + 4 + tail.size() > entry.payload_bytes || !read_at(offset,count,sizeof(count))) return false;
    const uint32_t n = read_u32(count);
    return n <= Chunk_Block_Grid::voxel_count && offset + 4 + uint64_t(n)*3 + tail.size() == entry.payload_bytes;
}

bool Region_File::open_locked() {
    if (m_open) return true;

    // A previous interrupted index load may have left the stream open.
    if (m_stream.is_open()) m_stream.close();
    m_stream.clear();
    std::error_code error;
    const auto status = std::filesystem::symlink_status(m_path, error);
    if (error && error != std::errc::no_such_file_or_directory) return false;
    if (std::filesystem::exists(status)) {
        m_stream.open(m_path, std::ios::binary | std::ios::in | std::ios::out);
        if (m_stream && read_header_locked()) {
            m_open = true;
            m_index_ready.store(true, std::memory_order_release);
            return true;
        }
        if (m_stream.is_open()) m_stream.close();
        m_stream.clear();
        m_index.clear();
        // Never create an empty world over an unreadable file (including an incompatible
        // version). Recovery is explicit; keep the original bytes and fail closed.
        LOG_ERROR("Region_File: unreadable region preserved: " + m_path.string());
        return false;
    }
    return create_empty_locked();
}

// ---------------------------------------------------------------------------
//  Аллокатор секторов
// ---------------------------------------------------------------------------
uint32_t Region_File::allocate_sectors_locked(uint32_t sector_count) {
    // Запись COW может использовать место за границей снимка, но не старые
    // дыры в его префиксе. Заголовок изменяется отдельно, его копия уже в памяти.
    const auto snapshot_limit = m_checkpoint_sector_limit.lock();
    const uint32_t min_sector = snapshot_limit ? *snapshot_limit : 0;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
        check_rust_range_layout<Free_Range>();
        Oc_Chunk_Storage_Allocation result{};
        if(!oc_chunk_storage_allocate(m_free_list.data(),m_free_list.size(),sector_count,min_sector,m_next_sector,&result))return 0;
        m_free_list.resize(result.len);
        if(result.gap_count)release_sectors_locked(result.gap_first,result.gap_count);
        m_next_sector=result.next;return result.first;
    }
#endif
    for (size_t i = 0; i < m_free_list.size(); ++i) {
        if (m_free_list[i].first_sector < min_sector || m_free_list[i].sector_count < sector_count) continue;

        const uint32_t first = m_free_list[i].first_sector;
        if (m_free_list[i].sector_count == sector_count) {
            m_free_list.erase(m_free_list.begin() + static_cast<long>(i));
        } else {
            m_free_list[i].first_sector += sector_count;
            m_free_list[i].sector_count -= sector_count;
        }
        return first;
    }

    const uint32_t first = std::max(m_next_sector, min_sector);
    if (sector_count > UINT32_MAX - first) return 0;
    if (first > m_next_sector) release_sectors_locked(m_next_sector, first - m_next_sector);
    m_next_sector = first + sector_count;
    return first;
}

void Region_File::release_sectors_locked(uint32_t first_sector, uint32_t sector_count) {
    if (sector_count == 0) return;

    m_free_list.push_back({first_sector, sector_count});
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    if(rust_storage_enabled()){
        check_rust_range_layout<Free_Range>();
        size_t merged=0;
        if(oc_chunk_storage_merge_free(m_free_list.data(),m_free_list.size(),&merged)){
            m_free_list.resize(merged);return;
        }
    }
#endif
    std::sort(m_free_list.begin(), m_free_list.end(),
              [](const Free_Range& a, const Free_Range& b) {
                  return a.first_sector < b.first_sector;
              });

    // Склеиваем соседние диапазоны, иначе файл со временем фрагментируется
    // в тысячу кусков по одному сектору.
    size_t used = 0;
    for (const auto range : m_free_list) {
        if (used && m_free_list[used-1].first_sector + m_free_list[used-1].sector_count == range.first_sector) {
            m_free_list[used-1].sector_count += range.sector_count;
        } else {
            m_free_list[used++] = range;
        }
    }
    m_free_list.resize(used);
}

// ---------------------------------------------------------------------------
//  Чтение / запись
// ---------------------------------------------------------------------------
bool Region_File::read_batch(const std::vector<Key>& keys, const std::vector<Chunk_Block_Grid*>& outs,
                             std::vector<uint8_t>& ok, std::vector<Resolved_Block_Light_Cache::Snapshot>* resolved,
                             std::vector<Resolved_Sky_Light_Cache::Snapshot>* sky,
                             std::vector<uint8_t>* procedural_cache) {
    ok.assign(keys.size(), 0);
    if(procedural_cache)procedural_cache->assign(keys.size(),0);
    if(resolved)resolved->assign(keys.size(),{});
    if(sky)sky->assign(keys.size(),{});
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!open_locked()) return false;

    // Читаем в порядке расположения на диске: последовательные чтения вместо прыжков по файлу.
    std::vector<std::pair<uint32_t, size_t>> order;
    order.reserve(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        const auto it = m_index.find(keys[i]);
        if (it != m_index.end()) order.push_back({it->second.first_sector, i});
    }
    std::sort(order.begin(), order.end());

    bool all_ok = true;
    for (const auto& [sector, i] : order) {
        (void)sector;
        ok[i] = read_locked(keys[i], *outs[i],false,resolved?&(*resolved)[i]:nullptr,false,sky?&(*sky)[i]:nullptr) ? 1 : 0;
        if(procedural_cache&&ok[i]&&!m_index_dirty.load(std::memory_order_acquire)){
            const auto at=m_index.find(keys[i]);
            if(at!=m_index.end())(*procedural_cache)[i]=at->second.procedural_cache&&
                at->second.checksummed&&!at->second.recovery_snapshot;
        }
        all_ok = all_ok && ok[i];
    }
    return all_ok;
}

bool Region_File::write_batch(const std::vector<Key>& keys, const std::vector<const Chunk_Block_Grid*>& blocks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!open_locked()) return false;

    bool all_ok = true;
    for (size_t i = 0; i < keys.size(); ++i) {
        all_ok = write_locked(keys[i], *blocks[i]) && all_ok;
    }
    // Индекс пишется один раз на всю пачку, а не на каждый чанк.
    all_ok = flush_locked() && all_ok;
    return all_ok;
}

bool Region_File::write_procedural_batch(const std::vector<Key>& keys,
                                         const std::vector<const Chunk_Block_Grid*>& blocks) {
    if (keys.size() != blocks.size()) return false;
    for (const auto* block : blocks) if (!block) return false;
    std::lock_guard lock(m_mutex);
    if (!open_locked()) return false;
    // The absence test and insert share the disk mutex with CPU/GPU writers.
    // Never overwrite a saved entry, including one staged by a failed commit.
    for (size_t i = 0; i < keys.size(); ++i) {
        if (m_index.find(keys[i]) != m_index.end()) continue;
        if (!write_locked(keys[i], *blocks[i],false,false,{},{},Write_Provenance::Procedural)) return false;
    }
    // A prior failure can leave staged records: skipping them must still flush.
    return flush_locked();
}

bool Region_File::write_batch_if_changed(const std::vector<Key>& keys,
                                         const std::vector<const Chunk_Block_Grid*>& blocks,
                                         std::span<const Resolved_Block_Light_Cache::Snapshot> block_light,
                                         std::span<const Resolved_Sky_Light_Cache::Snapshot> sky_light) {
    if (keys.size() != blocks.size() || (!block_light.empty() && block_light.size()!=keys.size()) ||
        (!sky_light.empty() && sky_light.size()!=keys.size())) return false;
    for (const auto* block : blocks) if (!block) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!open_locked()) return false;
    // A false/exception may leave valid staged records, but no success receipt.
    // A retry must still flush a dirty index even if all payloads match.
    for (size_t i = 0; i < keys.size(); ++i)
        if (!write_locked(keys[i], *blocks[i], true, false,
                          block_light.empty()?nullptr:block_light[i],
                          sky_light.empty()?nullptr:sky_light[i])) return false;
    return flush_locked();
}

bool Region_File::attach_verified_light(const Key& key,Resolved_Block_Light_Cache::Snapshot block,
                                        Resolved_Sky_Light_Cache::Snapshot sky, uint8_t* attached) {
    if(attached)*attached=0;
    namespace R=Resolved_Block_Light_Cache;
    namespace S=Resolved_Sky_Light_Cache;
    if(!block&&!sky)return true;
    std::lock_guard lock(m_mutex);
    if(!open_locked())return false;
    const auto it=m_index.find(key);
    if(it==m_index.end()||!it->second.checksummed||it->second.recovery_encoded)return true;
    const auto tag=optical_registry_tag();
    const R::D::Position center{key.x,key.y,key.z};
    const auto matches=[&](R::D::Position p,const R::Digest& digest){
        const auto entry=m_index.find({p[0],p[1],p[2]});
        if(digest==Resolved_Light_Proof::no_record)return entry==m_index.end();
        return entry!=m_index.end()&&entry->second.checksummed&&entry->second.optical_tag==tag&&entry->second.optical_digest==digest;
    };
    std::span<const uint8_t> field;
    if(block){
        R::Stamp stamp;std::array<R::D::Position,R::D::count> neighbours;
        if(!R::split(*block,stamp,field)||stamp.center!=center||!R::D::neighbours(center,neighbours))block.reset();
        else for(size_t i=0;i<R::count;++i)if(!matches(i?neighbours[i-1]:center,stamp.optics[i])){block.reset();break;}
    }
    if(sky){
        S::Stamp stamp;
        if(!S::split(*sky,stamp,field)||stamp.center!=center)sky.reset();
        else for(size_t i=0;i<stamp.optics.size();++i)if(!matches(S::key_at(center,i),stamp.optics[i])){sky.reset();break;}
    }
    if(!block&&!sky)return true;
    Chunk_Block_Grid current;R::Snapshot old_block;S::Snapshot old_sky;
    if(!read_locked(key,current,false,&old_block,true,&old_sky))return false;
    // Cache-only checkpoint cannot replace the durable blocks, even when a
    // newer metadata edit was queued after the capture. Read the current record.
    const uint8_t accepted=uint8_t((block?1u:0u)|(sky?2u:0u));
    if(block&&old_block&&*block==*old_block)block.reset();
    if(sky&&old_sky&&*sky==*old_sky)sky.reset();
    // An identical staged record is not a durable receipt until any pending
    // index commit also succeeds (including retries after failed fsync).
    const bool ok=(!block&&!sky)?flush_locked():
        (write_locked(key,current,true,false,block?std::move(block):std::move(old_block),
                         sky?std::move(sky):std::move(old_sky),Write_Provenance::Preserve)&&flush_locked());
    if(ok&&attached)*attached=accepted;
    return ok;
}

bool Region_File::write_recovery_batch(const std::vector<Key>& keys,
                                      const std::vector<const Chunk_Block_Grid*>& blocks) {
    if(keys.empty() || keys.size()!=blocks.size()) return false;
    for(const auto* block:blocks) if(!block) return false;
    std::lock_guard lock(m_mutex);
    if(!open_locked()) return false;
    for(const auto& key:keys) invalidate_recovery_snapshot(key);
    for(size_t i=0;i<keys.size();++i)
        if(!write_locked(keys[i],*blocks[i],true,true)) return false;
    if(!flush_locked()) return false;
    std::unique_lock index_lock(m_index_mutex);
    for(const auto& key:keys) {
        auto& entry = m_index.at(key);
        entry.recovery_snapshot = entry.recovery_encoded;
    }
    return true;
}

bool Region_File::recovery_snapshot_cached(const Key& key) const {
    if(!m_index_ready.load(std::memory_order_acquire)) return false;
    std::shared_lock lock(m_index_mutex);
    const auto it=m_index.find(key);
    return it!=m_index.end() && it->second.recovery_snapshot;
}

bool Region_File::invalidate_recovery_snapshot(const Key& key) {
    if(!m_index_ready.load(std::memory_order_acquire)) return false;
    std::unique_lock lock(m_index_mutex);
    const auto it=m_index.find(key);
    if(it==m_index.end()) return false;
    it->second.recovery_snapshot=false;
    return it->second.recovery_encoded;
}

bool Region_File::read_recovery_snapshot(const Key& key, Chunk_Block_Grid& blocks) {
    std::lock_guard lock(m_mutex);
    if(!recovery_snapshot_cached(key)) return false;
    try {
        if(read_locked(key,blocks,true)) return true;
    } catch(...) {
        invalidate_recovery_snapshot(key);
        throw;
    }
    invalidate_recovery_snapshot(key);
    return false;
}

bool Region_File::capture_block_light_dependencies(const Key& center,Block_Light_Dependency::Stamp& out) {
    namespace D=Block_Light_Dependency;
    std::array<D::Position,D::count> keys;
    D::Stamp next;next.center={center.x,center.y,center.z};
    if(!D::neighbours(next.center,keys))return false;
    // Do not open or create a file here. Failed/uncertain commits cannot
    // certify a persisted record. Lock order matches read/write paths.
    std::lock_guard lock(m_mutex);
    if(!m_open||m_index_dirty||!m_stream.good())return false;
    std::shared_lock index_lock(m_index_mutex);
    for(size_t i=0;i<keys.size();++i){
        const auto& p=keys[i];const auto it=m_index.find({p[0],p[1],p[2]});
        if(it==m_index.end())return false;
        const auto& e=it->second;
        if(!e.checksummed||!e.first_sector||!e.payload_bytes)return false;
        next.records[i]={e.first_sector,e.payload_bytes,e.format,e.checksum};
    }
    out=next;return true;
}

Region_File::Resolved_Light_Result Region_File::resolve_saved_block_light(const Key& center,
    Resolved_Block_Light_Cache::Levels& out,bool build_on_miss,Resolved_Light_Read_Stats* stats,
    Resolved_Block_Light_Cache::Stamp* proof,const Resolved_Light_Input* input) {
    namespace R=Resolved_Block_Light_Cache;
    using Result=Resolved_Light_Result;
    if(stats)*stats={};
#ifndef OPTICRAFT_TEST_RESOLVED_LIGHT_BUILD
    // Storage is restore-only in production. Rebuilds exist exclusively as
    // independent reference fixtures for the storage regression executables.
    build_on_miss=false;
#endif
    if(input&&!input->snapshot&&!build_on_miss)return Result::Unavailable;
    std::lock_guard lock(m_mutex);
    if(!m_open||m_index_dirty||!m_stream.good())return Result::Unavailable;
    R::Stamp stamp;stamp.center={center.x,center.y,center.z};
    std::array<R::D::Position,R::D::count> neighbours;
    if(!R::D::neighbours(stamp.center,neighbours))return Result::Unavailable;
    const auto& registry=Block_Registry::get_instance();
    const std::span<const bool> t(registry.sky_transparent_table(),registry.id_capacity());
    const std::span<const uint8_t> e(registry.light_emission_table(),registry.id_capacity());
    try{
        const auto tag=optical_registry_tag();
        // Hot path: the CRC-checked batch already supplied the target record.
        // Validate current committed optics under the same lock as writers.
        // Do not instantiate 27 palettes, read any payload, or rehash the center.
        if(input){
            const auto central=m_index.find(center);
            if(central==m_index.end()||!central->second.checksummed)return Result::Unavailable;
            if(central->second.recovery_encoded)build_on_miss=false;
            if(central->second.optical_tag==tag&&central->second.optical_digest!=input->optical)
                return Result::Unavailable;
            if(input->snapshot&&central->second.format>=k_format_resolved_light16){
                bool indexed=true;
                for(size_t i=0;i<R::count;++i){
                    const auto p=i?neighbours[i-1]:stamp.center;
                    const auto it=m_index.find({p[0],p[1],p[2]});
                    if(it==m_index.end()){stamp.optics[i]=Resolved_Light_Proof::no_record;continue;}
                    if(!it->second.checksummed)return Result::Unavailable;
                    if(it->second.optical_tag!=tag){indexed=false;break;}
                    stamp.optics[i]=it->second.optical_digest;
                }
                if(indexed){
                    R::Levels next;
                    if(stamp.optics[0]==input->optical&&R::restore(*input->snapshot,stamp,next)){
                        if(stats)stats->index_hits=R::count;
                        out=next;if(proof)*proof=stamp;return Result::Hit;
                    }
                    if(!build_on_miss)return Result::Unavailable;
                }
            }else if(!build_on_miss)return Result::Unavailable;
            // Cold/legacy index or requested rebuild: use the authoritative
            // current disk record, never write back metadata from a stale batch.
        }
        std::array<Chunk_Block_Grid,R::count> chunks;
        std::array<bool,R::count> loaded{};
        R::Snapshot cached;
        const auto key_at=[&](size_t i){const auto p=i?neighbours[i-1]:stamp.center;return Key{p[0],p[1],p[2]};};
        const auto load=[&](size_t i){
            const auto key=key_at(i);auto it=m_index.find(key);
            if(it==m_index.end()||!it->second.checksummed)return false;
            if(stats)++stats->payload_reads;
            if(!read_locked(key,chunks[i],false,i?nullptr:&cached,true)||!indexed_optics(chunks[i],stamp.optics[i]))return false;
            loaded[i]=true;
            // Lazy upgrade of a verified legacy entry; disk publication occurs
            // only on a subsequent normal COW page commit.
            {std::unique_lock index_lock(m_index_mutex);it->second.optical_digest=stamp.optics[i];it->second.optical_tag=tag;}
            return true;
        };
        const auto central=m_index.find(center);
        if(central==m_index.end())return Result::Unavailable;
        // Do not revoke durable GPU recovery provenance merely to warm a cache.
        if(central->second.recovery_encoded)build_on_miss=false;
        if(!build_on_miss&&central->second.format<k_format_resolved_light16)return Result::Unavailable;
        // A sparse stamp is only reusable in exactly the same logical world.
        // Reference builds continue to require an actual complete halo.
        bool sparse=false;
        for(size_t i=0;i<chunks.size();++i){
            const auto it=m_index.find(key_at(i));
            if(it==m_index.end()){
                if(central->second.format<k_format_resolved_light16)return Result::Unavailable;
                sparse=true;continue;
            }
            if(!it->second.checksummed)return Result::Unavailable;
        }
        if(!load(0)||(input&&stamp.optics[0]!=input->optical))return Result::Unavailable;
        if(!cached&&!build_on_miss)return Result::Unavailable;
        for(size_t i=1;i<chunks.size();++i){
            auto it=m_index.find(key_at(i));
            if(it==m_index.end()){stamp.optics[i]=Resolved_Light_Proof::no_record;continue;}
            if(!it->second.checksummed)return Result::Unavailable;
            if(it->second.optical_tag==tag){stamp.optics[i]=it->second.optical_digest;if(stats)++stats->index_hits;}
            else if(!load(i))return Result::Unavailable;
        }
        R::Levels next;
        if(cached&&R::restore(*cached,stamp,next)){out=next;if(proof)*proof=stamp;return Result::Hit;}
        if(!build_on_miss||sparse)return Result::Unavailable;
#ifdef OPTICRAFT_TEST_RESOLVED_LIGHT_BUILD
        // Building a field still reads and verifies every actual input. Never
        // derive voxel data from an index digest or a previous resolved field.
        for(size_t i=1;i<chunks.size();++i)if(!loaded[i]&&!load(i))return Result::Unavailable;
        R::solve(chunks,t,e,next);
        auto encoded=R::encode(stamp,chunks[0],t,e,next);
        if(!encoded||!write_locked(center,chunks[0],true,false,std::move(encoded),{},Write_Provenance::Preserve)||!flush_locked())return Result::Unavailable;
        out=next;if(proof)*proof=stamp;return Result::Built;
#else
        return Result::Unavailable;
#endif
    }catch(const std::bad_alloc&){return Result::Unavailable;}
}

Region_File::Resolved_Light_Result Region_File::resolve_saved_sky_light(const Key& center,
    Resolved_Sky_Light_Cache::Levels& out,bool has_sky,bool build_on_miss,
    Resolved_Light_Read_Stats* stats,Resolved_Sky_Light_Cache::Stamp* proof,
    const Resolved_Light_Input* input){
    namespace S=Resolved_Sky_Light_Cache;
    using Result=Resolved_Light_Result;
    if(stats)*stats={};
#ifndef OPTICRAFT_TEST_RESOLVED_LIGHT_BUILD
    // Storage is restore-only in production. Rebuilds exist exclusively as
    // independent reference fixtures for the storage regression executables.
    build_on_miss=false;
#endif
    const S::Position pos{center.x,center.y,center.z};
    const size_t count=S::dependency_count(pos);
    if(!has_sky||!count||(input&&!input->snapshot&&!build_on_miss))return Result::Unavailable;
    std::lock_guard lock(m_mutex);
    if(!m_open||m_index_dirty||!m_stream.good())return Result::Unavailable;
    const auto key_at=[&](size_t i){auto p=S::key_at(pos,i);return Key{p[0],p[1],p[2]};};
    try{
        const auto central=m_index.find(center);
        if(central==m_index.end())return Result::Unavailable;
        if(central->second.recovery_encoded)build_on_miss=false;
        if(!build_on_miss&&central->second.format!=k_format_resolved_sky16)return Result::Unavailable;
        bool sparse=false;
        for(size_t i=0;i<count;++i){const auto it=m_index.find(key_at(i));
            if(it==m_index.end()){
                if(central->second.format!=k_format_resolved_sky16)return Result::Unavailable;
                sparse=true;continue;
            }
            if(!it->second.checksummed)return Result::Unavailable;}
        S::Stamp stamp{pos,std::vector<S::Digest>(count)};
        const size_t ci=size_t(Config::world_max_chunk_y-center.y)*9+4;
        const auto tag=optical_registry_tag();
        // Batch already verified the target CRC. A warm index proves the
        // complete sky stamp without another payload read or palette decode.
        if(input){
            if(central->second.optical_tag==tag&&central->second.optical_digest!=input->optical)
                return Result::Unavailable;
            if(input->snapshot&&central->second.format==k_format_resolved_sky16){
                bool indexed=true;
                for(size_t i=0;i<count;++i){
                    const auto it=m_index.find(key_at(i));
                    if(it==m_index.end()){stamp.optics[i]=Resolved_Light_Proof::no_record;continue;}
                    if(it->second.optical_tag!=tag){indexed=false;break;}
                    stamp.optics[i]=it->second.optical_digest;
                }
                if(indexed){
                    S::Levels next;
                    if(stamp.optics[ci]==input->optical&&S::restore(*input->snapshot,stamp,next)){
                        if(stats)stats->index_hits=unsigned(count);
                        out=next;if(proof)*proof=std::move(stamp);return Result::Hit;
                    }
                    if(!build_on_miss)return Result::Unavailable;
                }
            }else if(!build_on_miss)return Result::Unavailable;
        }
        Chunk_Block_Grid target,scratch;
        S::Snapshot cached;Resolved_Block_Light_Cache::Snapshot block;
        if(stats)++stats->payload_reads;
        if(!read_locked(center,target,false,&block,true,&cached)||!indexed_optics(target,stamp.optics[ci]))return Result::Unavailable;
        if((input&&stamp.optics[ci]!=input->optical)||(!cached&&!build_on_miss))return Result::Unavailable;
        const auto load=[&](size_t i,Chunk_Block_Grid& grid){
            if(stats)++stats->payload_reads;
            if(!read_locked(key_at(i),grid,false,nullptr,true)||!indexed_optics(grid,stamp.optics[i]))return false;
            auto it=m_index.find(key_at(i));
            {std::unique_lock index_lock(m_index_mutex);it->second.optical_digest=stamp.optics[i];it->second.optical_tag=tag;}
            return true;
        };
        if(cached){
            for(size_t i=0;i<count;++i){if(i==ci)continue;
                auto it=m_index.find(key_at(i));
                if(it==m_index.end()){stamp.optics[i]=Resolved_Light_Proof::no_record;continue;}
                if(it->second.optical_tag==tag){stamp.optics[i]=it->second.optical_digest;if(stats)++stats->index_hits;}
                else if(!load(i,scratch))return Result::Unavailable;
            }
            S::Levels next;
            if(S::restore(*cached,stamp,next)){out=next;if(proof)*proof=std::move(stamp);return Result::Hit;}
        }
        if(!build_on_miss||sparse)return Result::Unavailable;
#ifdef OPTICRAFT_TEST_RESOLVED_LIGHT_BUILD
        const auto& registry=Block_Registry::get_instance();
        const std::span<const bool> t(registry.sky_transparent_table(),registry.id_capacity());
        static thread_local S::Solver solver;solver.reset(pos);
        for(size_t i=0;i<count;++i){
            if(i!=ci&&!load(i,scratch))return Result::Unavailable;
            if(!solver.add(S::key_at(pos,i),i==ci?target:scratch,t))return Result::Unavailable;
        }
        S::Levels next;
        if(!solver.finish(next))return Result::Unavailable;
        auto encoded=S::encode(stamp,next);
        if(!encoded||!write_locked(center,target,true,false,std::move(block),std::move(encoded),Write_Provenance::Preserve)||!flush_locked())return Result::Unavailable;
        out=next;if(proof)*proof=std::move(stamp);return Result::Built;
#else
        return Result::Unavailable;
#endif
    }catch(const std::bad_alloc&){return Result::Unavailable;}
}

bool Region_File::prepare_index() {
    std::lock_guard lock(m_mutex);
    return open_locked();
}

bool Region_File::try_light_optics(std::span<const Block_Light_Dependency::Position> positions,
                                   std::span<Resolved_Light_Proof::Digest> out) const {
    if(positions.size()!=out.size()||!m_index_ready.load(std::memory_order_acquire))return false;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||m_index_dirty.load(std::memory_order_acquire))return false;
    const auto tag=optical_registry_tag();
    for(size_t i=0;i<positions.size();++i){
        const auto p=positions[i];
        const auto it=m_index.find({p[0],p[1],p[2]});
        if(it==m_index.end()){out[i]=Resolved_Light_Proof::no_record;continue;}
        const auto& entry=it->second;
        if(!entry.checksummed||entry.optical_tag!=tag||entry.optical_digest==Resolved_Light_Proof::no_record)
            return false;
        out[i]=entry.optical_digest;
    }
    return true;
}

bool Region_File::collect_visual_candidates(const Key& center,int radius,size_t limit,
        std::vector<Key>& out,uint64_t& revision,int minRadius,int belowExclusive){
    out.clear();revision=0;
    if(radius<0||radius>128||minRadius>=radius||!limit||limit>128||
       std::abs(int64_t(center.x))>INT32_MAX-512||std::abs(int64_t(center.z))>INT32_MAX-512||
       center.y<Config::world_min_chunk_y||center.y>Config::world_max_chunk_y)return false;
    const auto low=page_key({center.x-radius,Config::world_min_chunk_y,center.z-radius});
    const auto high=page_key({center.x+radius,Config::world_max_chunk_y,center.z+radius});
    const auto mid=page_key(center);
    std::vector<Key> pages;
    for(int z=low.z;z<=high.z;++z)for(int x=low.x;x<=high.x;++x){
        const auto far=std::max({std::abs(int64_t(x)*8-center.x),std::abs(int64_t(x)*8+7-center.x),
                                 std::abs(int64_t(z)*8-center.z),std::abs(int64_t(z)*8+7-center.z)});
        for(int y=low.y;y<=high.y;++y)
            if(far>minRadius||int64_t(y)*8<belowExclusive)pages.push_back({x,y,z});
    }
    const auto score=[](const Key& a,const Key& b){return std::max(std::abs(int64_t(a.x)-b.x),std::abs(int64_t(a.z)-b.z))*8+std::abs(int64_t(a.y)-b.y);};
    const auto less=[&](const Key& a,const Key& b,const Key& c){
        const auto x=score(a,c),y=score(b,c);
        if(x!=y)return x<y;
        if(a.x!=b.x)return a.x<b.x;if(a.z!=b.z)return a.z<b.z;return a.y<b.y;
    };
    std::sort(pages.begin(),pages.end(),[&](const Key& a,const Key& b){return less(a,b,mid);});
    constexpr size_t pageBudget=512,recordBudget=8192;
    std::vector<Key> candidates;candidates.reserve(std::min(recordBudget,limit*8));
    {
        // The group membership is owned by the region writer mutex. Never
        // wait on fsync or open a world file from an optional visual lookup.
        std::unique_lock lock(m_mutex,std::try_to_lock);
        if(!lock||!m_index_ready.load(std::memory_order_acquire)||m_index_dirty.load(std::memory_order_acquire))return false;
        revision=m_generation;
        size_t visited=0,scanned=0;
        for(const auto& page:pages){
            if(visited++>=pageBudget||scanned>=recordBudget)break;
            const auto group=m_groups.find(page);if(group==m_groups.end())continue;
            for(const auto& key:group->second){
                if(scanned++>=recordBudget)break;
                const auto distance=std::max(std::abs(int64_t(key.x)-center.x),std::abs(int64_t(key.z)-center.z));
                if(distance>radius||(distance<=minRadius&&key.y>=belowExclusive))continue;
                const auto it=m_index.find(key);
                if(it!=m_index.end()&&!it->second.procedural_cache)candidates.push_back(key);
            }
        }
    }
    // Sort outside the region lock. The consumer checks the root revision
    // again before publication; candidates are never authoritative data.
    std::sort(candidates.begin(),candidates.end(),[&](const Key& a,const Key& b){return less(a,b,center);});
    if(candidates.size()>limit)candidates.resize(limit);
    out=std::move(candidates);
    return true;
}
bool Region_File::try_visual_revision(uint64_t revision){
    std::unique_lock lock(m_mutex,std::try_to_lock);
    return lock&&m_index_ready.load(std::memory_order_acquire)&&!m_index_dirty.load(std::memory_order_acquire)&&m_generation==revision;
}

bool Region_File::read_visual_batch(const std::vector<Key>& keys,const std::vector<Chunk_Block_Grid*>& grids,
        uint64_t revision,std::vector<Chunk_Residency::Visual_Record>& records,std::vector<uint8_t>& ok){
    records.clear();ok.clear();
    if(keys.size()!=grids.size()||keys.size()>24)return false;
    std::unique_lock lock(m_mutex,std::try_to_lock);
    if(!lock||!m_open||!m_index_ready.load(std::memory_order_acquire)||m_index_dirty.load(std::memory_order_acquire)||m_generation!=revision)return false;
    records.resize(keys.size());ok.resize(keys.size());
    std::vector<std::pair<uint32_t,size_t>> order;
    for(size_t i=0;i<keys.size();++i){
        const auto it=m_index.find(keys[i]);
        if(grids[i]&&it!=m_index.end()&&it->second.checksummed&&!it->second.procedural_cache)
            order.emplace_back(it->second.first_sector,i);
    }
    std::sort(order.begin(),order.end());
    for(const auto& [sector,i]:order){
        const auto& key=keys[i];const auto& e=m_index.at(key);
        if(!read_locked(key,*grids[i],false,nullptr,true))continue;
        records[i]={key.x,key.y,key.z,sector,e.payload_bytes,e.format,e.checksum};ok[i]=1;
    }
    return true;
}
Chunk_Residency::Visual_Validation Region_File::try_visual_records(std::span<const Chunk_Residency::Visual_Record> records)const{
    using V=Chunk_Residency::Visual_Validation;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||!m_index_ready.load(std::memory_order_acquire))return V::Busy;
    for(const auto& r:records){
        const auto it=m_index.find({r.x,r.y,r.z});
        if(it==m_index.end())return V::Changed;
        const auto& e=it->second;
        if(!e.checksummed||e.procedural_cache||e.first_sector!=r.sector||e.payload_bytes!=r.bytes||
            e.format!=r.format||e.checksum!=r.checksum)return V::Changed;
    }
    return V::Match;
}
std::optional<uint64_t> Region_File::try_visual_records_mask(std::span<const Chunk_Residency::Visual_Record> records)const{
    if(records.size()>64)return std::nullopt;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||!m_index_ready.load(std::memory_order_acquire))return std::nullopt;
    uint64_t result=0;
    for(size_t i=0;i<records.size();++i){
        const auto& r=records[i];const auto it=m_index.find({r.x,r.y,r.z});
        if(it==m_index.end())continue;
        const auto& e=it->second;
        if(e.checksummed&&!e.procedural_cache&&e.first_sector==r.sector&&e.payload_bytes==r.bytes&&
            e.format==r.format&&e.checksum==r.checksum)result|=uint64_t{1}<<i;
    }
    return result;
}
Region_File::Admission Region_File::try_admission(const Key& key) const {
    if(!m_index_ready.load(std::memory_order_acquire))return Admission::Unknown;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||!m_index_ready.load(std::memory_order_acquire))return Admission::Unknown;
    const auto it=m_index.find(key);
    if(it==m_index.end())return Admission::Absent;
    return it->second.recovery_snapshot?Admission::Recovery:Admission::Saved;
}

Region_File::Presence Region_File::cached_presence(const Key& key) const {
    if (!m_index_ready.load(std::memory_order_acquire)) return Presence::Unknown;
    std::shared_lock lock(m_index_mutex);
    return m_index.find(key) == m_index.end() ? Presence::Absent : Presence::Present;
}

bool Region_File::try_cached_column_absent(int x,int z,int min_y,int max_y)const{
    if(min_y<Config::world_min_chunk_y||max_y>Config::world_max_chunk_y||min_y>max_y||!m_index_ready.load(std::memory_order_acquire))return false;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||!m_index_ready.load(std::memory_order_acquire))return false;
    for(int y=min_y;y<=max_y;++y)if(m_index.contains({x,y,z}))return false;
    return true;
}

bool Region_File::try_cached_column_reproducible(int x,int z,int min_y,int max_y)const{
    if(min_y<Config::world_min_chunk_y||max_y>Config::world_max_chunk_y||min_y>max_y||
        !m_index_ready.load(std::memory_order_acquire)||m_index_dirty.load(std::memory_order_acquire))return false;
    std::shared_lock lock(m_index_mutex,std::try_to_lock);
    if(!lock||!m_index_ready.load(std::memory_order_acquire)||m_index_dirty.load(std::memory_order_acquire))return false;
    for(int y=min_y;y<=max_y;++y){
        const auto i=m_index.find({x,y,z});
        if(i!=m_index.end()&&!i->second.procedural_cache)return false;
    }
    return true;
}
bool Region_File::contains(const Key& key) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!open_locked()) return false;
    return m_index.find(key) != m_index.end();
}

bool Region_File::confirmed_absent(const Key& key) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_open && m_stream.good() && m_index.find(key)==m_index.end();
}

bool Region_File::read(const Key& key, Chunk_Block_Grid& blocks,bool* procedural_cache) {
    if(procedural_cache)*procedural_cache=false;
    std::lock_guard<std::mutex> lock(m_mutex);
    const bool ok=read_locked(key, blocks);
    if(procedural_cache&&ok&&!m_index_dirty.load(std::memory_order_acquire)){
        const auto at=m_index.find(key);
        if(at!=m_index.end())*procedural_cache=at->second.procedural_cache&&
            at->second.checksummed&&!at->second.recovery_snapshot;
    }
    return ok;
}

bool Region_File::read_light_cache_candidate(const Key& key,Chunk_Block_Grid& blocks) {
    std::lock_guard lock(m_mutex);
    if(!m_open||m_index_dirty||!m_stream.good())return false;
    const auto it=m_index.find(key);
    if(it==m_index.end()||it->second.format<k_format_initial_sky16||!it->second.checksummed)return false;
    return read_locked(key,blocks)&&bool(blocks.initial_sky_cache());
}

bool Region_File::read_locked(const Key& key, Chunk_Block_Grid& blocks, bool require_recovery,
    Resolved_Block_Light_Cache::Snapshot* resolved, bool strict_optics, Resolved_Sky_Light_Cache::Snapshot* resolved_sky) {
    if(resolved_sky)resolved_sky->reset();
    if(resolved)resolved->reset();
    if (!open_locked()) return false;

    auto it = m_index.find(key);
    if (it == m_index.end()) return false;

    const Entry entry = [&]{std::shared_lock lock(m_index_mutex);return it->second;}();
    if (entry.payload_bytes == 0 || (require_recovery &&
        (!entry.recovery_snapshot || !entry.checksummed || entry.format != k_format_blocks_meta16))) return false;

    m_scratch_read.resize(entry.payload_bytes);
    m_stream.seekg(static_cast<std::streamoff>(entry.first_sector) * k_sector_size,
                   std::ios::beg);
    m_stream.read(reinterpret_cast<char*>(m_scratch_read.data()),
                  static_cast<std::streamsize>(entry.payload_bytes));
    if (!m_stream) {
        m_stream.clear();
        {std::unique_lock index_lock(m_index_mutex);it->second.optical_tag=0;}
        LOG_WARN("Region_File: short read for chunk " + std::to_string(key.x) + "," +
                 std::to_string(key.y) + "," + std::to_string(key.z));
        return false;
    }

    if (entry.checksummed && crc32(m_scratch_read.data(), m_scratch_read.size()) != entry.checksum) {
        {std::unique_lock index_lock(m_index_mutex);it->second.optical_tag=0;}
        LOG_ERROR("Region_File: payload checksum mismatch in " + m_path.string());
        return false;
    }
    blocks.set_initial_sky_cache({});
    blocks.clear_meta();

    // Внутри чанк хранится палитрой (см. Chunk_Block_Grid). На диске — плоские id: новые форматы
    // пишут uint16 на воксель, старые (0..2) — байт на воксель; оба читаются и приводятся к Block_ID.
    std::vector<Block_ID>& flat = m_scratch_flat;
    flat.resize(Chunk_Block_Grid::voxel_count);
    const uint8_t* p = m_scratch_read.data();
    const size_t total = m_scratch_read.size();

    // Декодирует блоки из буфера нужной ширины: wide — по uint16 на воксель, иначе по байту.
    const auto decode = [&flat](const uint8_t* data, size_t length, bool rle, bool wide) -> bool {
        const size_t count = flat.size();
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled())return oc_chunk_storage_decode_blocks(data,length,rle,wide,flat.data(),count);
#endif
        if (wide) {
            if (rle) return decompress_rle<Block_ID>(data, length, flat.data(), count);
            if (length != count * sizeof(Block_ID)) return false;
            std::memcpy(flat.data(), data, length);
            return true;
        }
        std::vector<uint8_t> narrow(count);
        if (rle) {
            if (!decompress_rle<uint8_t>(data, length, narrow.data(), count)) return false;
        } else {
            if (length != count) return false;
            std::memcpy(narrow.data(), data, count);
        }
        for (size_t k = 0; k < count; ++k) flat[k] = narrow[k];
        return true;
    };
    // Id, которых нет в blocks.json (битые или устаревшие данные), превращаем в воздух.
    bool sanitized=false;
    const auto sanitize = [&flat,require_recovery,strict_optics,&sanitized]() {
        const Block_Registry& registry = Block_Registry::get_instance();
        for (Block_ID& id : flat) {
            if (!registry.is_known(id)) {
                if (require_recovery || strict_optics) return false;
                id = static_cast<Block_ID>(Block_Types::Air);
                sanitized=true;
            }
        }
        return true;
    };

    if (entry.format == k_format_raw || entry.format == k_format_rle) {
        if (entry.format == k_format_raw && entry.payload_bytes != Chunk_Block_Grid::voxel_count) return false;
        if (!decode(p, total, entry.format == k_format_rle, false)) return false;
        if (!sanitize()) return false;
        blocks.assign_flat(flat.data());
        return true;
    }
    if (entry.format == k_format_raw16 || entry.format == k_format_rle16) {
        if (!decode(p, total, entry.format == k_format_rle16, true)) return false;
        if (!sanitize()) return false;
        blocks.assign_flat(flat.data());
        return true;
    }
    if (entry.format == k_format_blocks_meta || entry.format == k_format_blocks_meta16 ||
        entry.format == k_format_initial_sky16 || entry.format == k_format_resolved_light16 || entry.format == k_format_resolved_sky16) {
        uint8_t encoding=0;
        size_t blocks_len=0,offset=0;
        uint32_t meta_count=0;
        bool ordered=true;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            Oc_Chunk_Storage_Meta_Layout layout{};
            if(!oc_chunk_storage_parse_meta(p,total,Chunk_Block_Grid::voxel_count,require_recovery,&layout))
                return false;
            encoding=layout.encoding;blocks_len=layout.blocks_len;
            offset=layout.meta_offset;meta_count=layout.meta_count;ordered=layout.ordered!=0;
        }else
#endif
        {
            if(total<1+4)return false;
            encoding=p[0];if(encoding>1)return false;
            uint32_t n=0;std::memcpy(&n,p+1,sizeof(n));blocks_len=n;
            offset=1+4+blocks_len;
            if(offset+4>total)return false;
            std::memcpy(&meta_count,p+offset,sizeof(meta_count));offset+=4;
            if(offset+uint64_t(meta_count)*3>total)return false;
            if(require_recovery){
                const uint64_t end=offset+uint64_t(meta_count)*3;
                if(meta_count>Chunk_Block_Grid::voxel_count||end+recovery_marker.size()!=total||
                    !std::equal(recovery_marker.begin(),recovery_marker.end(),p+end))return false;
            }
            uint16_t previous=0;
            for(uint32_t k=0;k<meta_count;++k){
                uint16_t index=0;std::memcpy(&index,p+offset+size_t(k)*3,sizeof(index));
                if(require_recovery&&index>=Chunk_Block_Grid::voxel_count)return false;
                ordered&=index>=previous;previous=index;
            }
        }
        if(!decode(p+1+4,blocks_len,encoding==1,entry.format!=k_format_blocks_meta))return false;
        if(!sanitize())return false;
        blocks.assign_flat(flat.data());
        const auto meta_index=[&](uint32_t k){
            uint16_t index=0;
            std::memcpy(&index,p+offset+size_t(k)*3,sizeof(index));
            return index;
        };
        if(ordered){
            for(uint32_t k=0;k<meta_count;++k)
                blocks.set_meta_by_index(meta_index(k),p[offset+size_t(k)*3+2]);
        }else{
            // Старые сохранения записывали пары в порядке правок.
            // Сортируем единожды, чтобы не вставлять в середину на каждом шаге.
            std::vector<uint32_t> legacy;
            legacy.reserve(std::min<uint32_t>(meta_count,Chunk_Block_Grid::voxel_count));
            for(uint32_t k=0;k<meta_count;++k){
                const auto index=meta_index(k);
                const auto value=p[offset+size_t(k)*3+2];
                if(index<Chunk_Block_Grid::voxel_count&&value)legacy.push_back((uint32_t(index)<<8)|value);
            }
            std::stable_sort(legacy.begin(),legacy.end(),[](uint32_t a,uint32_t b){return (a>>8)<(b>>8);});
            for(const auto entry:legacy)blocks.set_meta_by_index(entry>>8,static_cast<uint8_t>(entry));
        }
        // A corrupt/unknown optional seed is a cache miss, not lost blocks.
        // The record CRC has already been checked; never retain a seed if IDs were sanitized.
        if(entry.format>=k_format_initial_sky16 && !sanitized){
            const size_t end=offset+size_t(meta_count)*3;
            auto tail=std::span<const uint8_t>(p+end,total-end);
            if(entry.format>=k_format_resolved_light16){
                // v7: [local length][local][block]. v8: [local length][block length][local][block][sky].
                const bool sky_format=entry.format==k_format_resolved_sky16;
                const size_t header=sky_format?8:4;
                if(tail.size()<header)return true;
                const size_t n=Initial_Sky_Cache::get32(tail,0);
                if(n>Initial_Sky_Cache::max_bytes||n>tail.size()-header)return true;
                const size_t bn=sky_format?Initial_Sky_Cache::get32(tail,4):tail.size()-header-n;
                if(bn>Resolved_Block_Light_Cache::max_bytes||bn>tail.size()-header-n)return true;
                const auto final=tail.subspan(header+n,bn);
                if(resolved&&entry.checksummed){
                    Resolved_Block_Light_Cache::Stamp stamp;std::span<const uint8_t> field;
                    if(Resolved_Block_Light_Cache::split(final,stamp,field))try {
                        *resolved=std::make_shared<const Initial_Sky_Cache::Bytes>(final.begin(),final.end());
                    }catch(const std::bad_alloc&){}
                }
                if(sky_format&&resolved_sky&&entry.checksummed)try{
                    const auto final_sky=tail.subspan(header+n+bn);
                    Resolved_Sky_Light_Cache::Stamp stamp;std::span<const uint8_t> field;
                    if(Resolved_Sky_Light_Cache::split(final_sky,stamp,field))
                        *resolved_sky=std::make_shared<const Initial_Sky_Cache::Bytes>(final_sky.begin(),final_sky.end());
                }catch(const std::bad_alloc&){}
                tail=tail.subspan(header,n);
            }
            if(tail.size()<=Initial_Sky_Cache::max_bytes && Local_Block_Light_Cache::supported(tail)){
                try {blocks.set_initial_sky_cache(std::make_shared<const Initial_Sky_Cache::Bytes>(tail.begin(),tail.end()));}
                catch(const std::bad_alloc&) {} // optional cache cannot fail a valid block load
            }
        }
        return true;
    }
    return false;
}

bool Region_File::write(const Key& key, const Chunk_Block_Grid& blocks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    // Одиночная запись используется аварийным путём Chunk_IO и миграцией legacy-файлов.
    // Она обязана закрепить новый индекс на диске так же, как write_batch, прежде чем
    // вызывающий код подтвердит успех или удалит исходный legacy-файл.
    if (!write_locked(key, blocks)) return false;
    return flush_locked();
}

bool Region_File::write_if_changed(const Key& key, const Chunk_Block_Grid& blocks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!write_locked(key, blocks, true)) return false;
    return flush_locked();
}

bool Region_File::write_locked(const Key& key, const Chunk_Block_Grid& blocks, bool compare_existing, bool recovery,
                              Resolved_Block_Light_Cache::Snapshot resolved, Resolved_Sky_Light_Cache::Snapshot resolved_sky,
                              Write_Provenance provenance) {
    if (!open_locked()) return false;

    // A normal write (including a byte-identical CPU save) revokes provenance.
    const bool had_recovery_marker = invalidate_recovery_snapshot(key);
    static const bool prefix_reuse = [] {
        const char* setting = std::getenv("OPTICRAFT_ORGASM_RECOVERY_PREFIX");
        return !setting || std::strcmp(setting,"0")!=0;
    }();
    const bool prefix_candidate = prefix_reuse && compare_existing && !recovery && had_recovery_marker;
    // Preserve the optional resolved field across optically equivalent saves.
    // It is never adopted without rechecking the *current* durable halo.
    // Read before unpacking the new blocks: read_locked reuses our scratch.
    if(!recovery&&(!resolved||!resolved_sky)){
        const auto it=m_index.find(key);
        if(it!=m_index.end()&&((!resolved&&it->second.format>=k_format_resolved_light16)||
                              (!resolved_sky&&it->second.format==k_format_resolved_sky16)))try{
            Chunk_Block_Grid previous;Resolved_Block_Light_Cache::Snapshot candidate,sky_candidate;
            if(read_locked(key,previous,false,&candidate,true,&sky_candidate)){
                namespace R=Resolved_Block_Light_Cache;
                R::Digest digest;
                if(indexed_optics(blocks,digest)){
                    std::span<const uint8_t> field;
                    R::Stamp stamp;
                    if(!resolved&&candidate&&R::split(*candidate,stamp,field)&&stamp.center==R::D::Position{key.x,key.y,key.z}&&digest==stamp.optics[0])resolved=std::move(candidate);
                    namespace S=Resolved_Sky_Light_Cache;
                    S::Stamp ss;
                    if(!resolved_sky&&sky_candidate&&S::split(*sky_candidate,ss,field)&&ss.center==S::Position{key.x,key.y,key.z}){
                        const size_t i=size_t(Config::world_max_chunk_y-key.y)*9+4;
                        if(digest==ss.optics[i])resolved_sky=std::move(sky_candidate);
                    }
                }
            }
        }catch(const std::bad_alloc&){} // optional cache must not prevent a save
    }
    // Same 16-bit IDs and same RLE-vs-raw choice. Read immutable packed
    // palette words directly when possible, avoiding the full flat field.
    std::vector<Block_ID>& flat = m_scratch_flat;
    constexpr size_t raw_bytes=Chunk_Block_Grid::voxel_count*sizeof(Block_ID);
    static const bool packed_rle=[]{
        const char* v=std::getenv("OPTICRAFT_REGION_PACKED_RLE");return !v||v[0]!='0';
    }();
    auto encoded=Packed_Block_Rle::Result::Invalid;
    const uint8_t* encoded_data=nullptr;
    size_t encoded_size=0;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
    // Borrowed Rust scratch is valid through this whole write: no second
    // encode occurs before the bytes are copied or committed by the owner.
    const auto take_rust=[&](Oc_Chunk_Storage_Encoded result){
        if(result.status==0&&result.data&&result.len&&result.len<raw_bytes){
            encoded_data=result.data;encoded_size=result.len;
            return Packed_Block_Rle::Result::Rle;
        }
        return result.status==1?Packed_Block_Rle::Result::Raw:Packed_Block_Rle::Result::Invalid;
    };
#endif
    if(packed_rle){
        // Scratch belongs to this writer thread, never the stored snapshot.
        // At most one section's packed words (64 KiB).
        static thread_local std::vector<uint64_t> words;
        if(blocks.palette_index_bits())blocks.copy_palette_words(words);
        else words.clear();
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            const auto& palette=blocks.palette();
            encoded=take_rust(oc_chunk_storage_encode_packed(blocks.palette_index_bits(),palette.data(),palette.size(),
                words.data(),words.size(),Chunk_Block_Grid::voxel_count));
        }else
#endif
        {
            encoded=Packed_Block_Rle::encode(blocks.palette_index_bits(),blocks.palette(),words,
                Chunk_Block_Grid::voxel_count,m_scratch_compress);
            if(encoded==Packed_Block_Rle::Result::Rle){encoded_data=m_scratch_compress.data();encoded_size=m_scratch_compress.size();}
        }
    }
    bool use_rle=encoded==Packed_Block_Rle::Result::Rle;
    if(!use_rle){
        flat.resize(Chunk_Block_Grid::voxel_count);
        blocks.unpack(flat.data());
        if(encoded==Packed_Block_Rle::Result::Invalid){
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
            if(rust_storage_enabled())encoded=take_rust(oc_chunk_storage_encode_flat(flat.data(),flat.size()));
#endif
            if(encoded==Packed_Block_Rle::Result::Invalid){
                compress_rle<Block_ID>(flat.data(),flat.size(),m_scratch_compress);
                if(m_scratch_compress.size()<raw_bytes){
                    encoded=Packed_Block_Rle::Result::Rle;
                    encoded_data=m_scratch_compress.data();encoded_size=m_scratch_compress.size();
                }
            }
            use_rle=encoded==Packed_Block_Rle::Result::Rle;
        }
    }
    const uint8_t* block_bytes=use_rle?encoded_data:
        reinterpret_cast<const uint8_t*>(flat.data());
    const uint32_t block_len = static_cast<uint32_t>(use_rle ? encoded_size : raw_bytes);

    const uint8_t* payload = block_bytes;
    uint32_t payload_bytes = block_len;
    uint32_t format = use_rle ? k_format_rle16 : k_format_raw16;
    // Владелец payload для формата с метаданными должен жить до m_stream.write ниже.
    // Если объявить этот vector внутри if (blocks.has_meta()), указатель payload станет
    // висячим сразу после выхода из блока if, и на диск попадут случайные байты.
    std::vector<uint8_t> meta_payload;

    // Чанк с метаданными блоков: оборачиваем блоки (как выбраны выше) и дописываем метаданные.
    // Плотный формат: [1 байт use_rle][4 байта block_len][block bytes][4 байта meta_count]
    // затем meta_count записей по 3 байта: [uint16_t index][uint8_t value]. Формат на диске
    // тот же, что и раньше (старые файлы читаются без изменений).
    const auto& entries=blocks.packed_meta_entries();
    const auto has_value=[](uint32_t word){return Chunk_MetaWord::value(word)!=0;};
    const auto meta_count=static_cast<uint32_t>(std::count_if(entries.begin(),entries.end(),has_value));
    const auto& sky=blocks.initial_sky_cache();
    const bool with_sky=!recovery && sky && sky->size()<=Initial_Sky_Cache::max_bytes &&
        Local_Block_Light_Cache::supported(*sky);
    const bool with_resolved=!recovery&&resolved&&resolved->size()<=Resolved_Block_Light_Cache::max_bytes;
    const bool with_final_sky=!recovery&&resolved_sky&&resolved_sky->size()<=Resolved_Sky_Light_Cache::max_bytes;
    // Keep the metadata-free container on identical later saves too; otherwise
    // the next CPU checkpoint would rewrite the just-revoked prefix as raw/RLE.
    const auto previous_container=m_index.find(key);
    const bool retain_empty_container=prefix_reuse && compare_existing && !recovery &&
        previous_container!=m_index.end() && previous_container->second.format==k_format_blocks_meta16 &&
        previous_container->second.payload_bytes==block_len+9;
    if (meta_count || recovery || with_sky || with_resolved || with_final_sky || prefix_candidate || retain_empty_container) {
        bool rust_wrapped=false;
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            const size_t base=1+4+block_len+4+size_t(meta_count)*3;
            const bool keep_recovery=recovery&&base+recovery_marker.size()<=max_payload_bytes;
            const uint32_t flags=uint32_t(keep_recovery)|uint32_t(with_sky)*2u|
                                 uint32_t(with_resolved)*4u|uint32_t(with_final_sky)*8u;
            const auto packed=oc_chunk_storage_wrap_meta(uint8_t(use_rle),block_bytes,block_len,
                entries.data(),entries.size(),
                with_sky?sky->data():nullptr,with_sky?sky->size():0,
                with_resolved?resolved->data():nullptr,with_resolved?resolved->size():0,
                with_final_sky?resolved_sky->data():nullptr,with_final_sky?resolved_sky->size():0,flags);
            if(packed.status==0&&packed.data&&packed.len<=UINT32_MAX){
                payload=packed.data;payload_bytes=static_cast<uint32_t>(packed.len);
                recovery=keep_recovery;rust_wrapped=true;
            }
        }
#endif
        if(!rust_wrapped){
        meta_payload.reserve(1 + 4 + block_len + 4 + static_cast<size_t>(meta_count) * 3 +
                             (with_sky?sky->size():0)+(with_resolved?resolved->size():0)+(with_final_sky?8+resolved_sky->size():with_resolved?4:0));
        meta_payload.push_back(use_rle ? 1 : 0);
        const auto append_u32 = [&meta_payload](uint32_t v) {
            const uint8_t* b = reinterpret_cast<const uint8_t*>(&v);
            meta_payload.insert(meta_payload.end(), b, b + sizeof(v));
        };
        append_u32(block_len);
        meta_payload.insert(meta_payload.end(), block_bytes, block_bytes + block_len);
        append_u32(meta_count);
        for (const auto word:entries) {
            const uint8_t value=Chunk_MetaWord::value(word);
            if(!value)continue; // zero is implicit in all region readers
            const uint16_t index=static_cast<uint16_t>(Chunk_MetaWord::index(word));
            const uint8_t* b = reinterpret_cast<const uint8_t*>(&index);
            meta_payload.insert(meta_payload.end(), b, b + sizeof(index));
            meta_payload.push_back(value);
        }
        // No extension can exceed the existing v1-v3 reader's payload bound.
        // Such pathological records remain recoverable via the CPU loader.
        if (recovery && meta_payload.size()+recovery_marker.size() <= max_payload_bytes)
            meta_payload.insert(meta_payload.end(),recovery_marker.begin(),recovery_marker.end());
        else recovery = false;
        if(with_resolved||with_final_sky)append_u32(with_sky?static_cast<uint32_t>(sky->size()):0);
        if(with_final_sky)append_u32(with_resolved?static_cast<uint32_t>(resolved->size()):0);
        if(with_sky)meta_payload.insert(meta_payload.end(),sky->begin(),sky->end());
        if(with_resolved)meta_payload.insert(meta_payload.end(),resolved->begin(),resolved->end());
        if(with_final_sky)meta_payload.insert(meta_payload.end(),resolved_sky->begin(),resolved_sky->end());
        payload = meta_payload.data();
        payload_bytes = static_cast<uint32_t>(meta_payload.size());
        }
        format = with_final_sky?k_format_resolved_sky16:with_resolved?k_format_resolved_light16:with_sky?k_format_initial_sky16:k_format_blocks_meta16;
    }

    const uint32_t needed_sectors = (payload_bytes + k_sector_size - 1) / k_sector_size;

    // Используем copy-on-write: сначала записываем новый payload в отдельный диапазон,
    // затем обновляем индекс и заголовок. Нельзя переписывать старые сектора на месте:
    // если приложение/ОС завершится посреди записи, старый индекс должен продолжать
    // ссылаться на целую предыдущую версию пользовательского чанка.
    Entry entry;
    try { if(indexed_optics(blocks,entry.optical_digest))entry.optical_tag=optical_registry_tag(); }
    catch(const std::bad_alloc&) {} // optional index acceleration must not prevent saving
    const auto old = m_index.find(key);
    const bool had_old_entry = old != m_index.end();
    const Entry old_entry = [&]{std::shared_lock lock(m_index_mutex);return had_old_entry ? old->second : Entry{};}();
    // A normal CPU write must promote even an identical procedural image;
    // only explicitly reproducible insert-only writes set this bit.
    entry.procedural_cache=provenance==Write_Provenance::Procedural||
        (provenance==Write_Provenance::Preserve&&had_old_entry&&old_entry.procedural_cache);
    // CRC is a filter, never proof of equality. Read the existing encoded
    // payload under the same disk lock; no per-chunk RAM shadow or hash table.
    const uint32_t checksum = crc32(payload, payload_bytes);
    // The recovery suffix is outside the logical block/metadata payload.
    // Both roots can share the exact same immutable sector extent, with
    // different logical lengths and CRCs. Never edit the suffix in place:
    // the previous root must remain valid until the new root is durable.
    if (prefix_candidate && had_old_entry && old_entry.checksummed &&
        old_entry.recovery_encoded && old_entry.format == k_format_blocks_meta16 &&
        format == k_format_blocks_meta16 && old_entry.first_sector &&
        old_entry.sector_count == needed_sectors &&
        old_entry.payload_bytes == payload_bytes + recovery_marker.size() &&
        old_entry.checksum == crc32(recovery_marker.data(), recovery_marker.size(), checksum)) {
        m_scratch_read.resize(old_entry.payload_bytes);
        m_stream.seekg(static_cast<std::streamoff>(old_entry.first_sector) * k_sector_size,
                       std::ios::beg);
        m_stream.read(reinterpret_cast<char*>(m_scratch_read.data()), old_entry.payload_bytes);
        if (m_stream &&
            std::memcmp(payload, m_scratch_read.data(), payload_bytes)==0 &&
            std::memcmp(recovery_marker.data(), m_scratch_read.data()+payload_bytes,
                        recovery_marker.size())==0) {
            m_dirty_pages.insert(page_key(key));
            entry.first_sector = old_entry.first_sector;
            entry.sector_count = old_entry.sector_count;
            entry.payload_bytes = payload_bytes;
            entry.format = format;
            entry.checksummed = true;
            entry.checksum = checksum;
            {std::unique_lock index_lock(m_index_mutex);old->second=entry;m_index_dirty=true;}
            return true;
        }
        m_stream.clear();
    }
    if (compare_existing && had_old_entry && old_entry.checksummed &&
        old_entry.format == format && old_entry.payload_bytes == payload_bytes &&
        old_entry.checksum == checksum) {
        m_scratch_read.resize(payload_bytes);
        m_stream.seekg(static_cast<std::streamoff>(old_entry.first_sector) * k_sector_size,
                       std::ios::beg);
        m_stream.read(reinterpret_cast<char*>(m_scratch_read.data()), payload_bytes);
        if (m_stream && std::memcmp(payload, m_scratch_read.data(), payload_bytes) == 0) {
            // No payload rewrite for a legacy cache or an equivalent save.
            // A metadata-only COW index commit is permitted if its tag changed.
            const bool update_optics=entry.optical_tag&&(old_entry.optical_tag!=entry.optical_tag||old_entry.optical_digest!=entry.optical_digest);
            if(update_optics||old_entry.procedural_cache!=entry.procedural_cache) {
                m_dirty_pages.insert(page_key(key));
                {
                    std::unique_lock index_lock(m_index_mutex);
                    old->second.procedural_cache=entry.procedural_cache;
                    if(update_optics){old->second.optical_tag=entry.optical_tag;old->second.optical_digest=entry.optical_digest;}
                }
                m_index_dirty=true;
            }
            return true; // caller MUST still flush a dirty index
        }
        // Corrupt/short reads are not equality; try a fresh COW write.
        m_stream.clear();
    }


    const Key group = page_key(key);
    // Reserve all secondary index storage before publishing the new entry.
    // A failed admission must not leave an entry absent from its spatial page,
    // or retire the old payload twice during a retry.
    m_free_list.reserve(m_free_list.size()+1);
    if (had_old_entry) m_retired_data_ranges.reserve(m_retired_data_ranges.size()+1);
    auto [group_it, group_inserted] = m_groups.try_emplace(group);
    bool dirty_inserted = false;
    bool committed = false;
    const auto rollback = [&] {
        if (committed) return;
        if (dirty_inserted) m_dirty_pages.erase(group);
        if (group_inserted) m_groups.erase(group_it);
        if (entry.first_sector) release_sectors_locked(entry.first_sector, needed_sectors);
    };
    try {
        if (!had_old_entry) group_it->second.reserve(group_it->second.size()+1);
        dirty_inserted = m_dirty_pages.insert(group).second;
        entry.first_sector = allocate_sectors_locked(needed_sectors);
        if (!entry.first_sector) { rollback(); return false; }
        entry.sector_count = needed_sectors;
        entry.payload_bytes = payload_bytes;
        entry.format = format;
        entry.checksummed = true;
        entry.checksum = checksum;
        entry.recovery_encoded = recovery;
        m_stream.seekp(static_cast<std::streamoff>(entry.first_sector) * k_sector_size, std::ios::beg);
        m_stream.write(reinterpret_cast<const char*>(payload), payload_bytes);
        if (!m_stream) {
            m_stream.clear();
            rollback();
            return false;
        }
        {
            std::unique_lock index_lock(m_index_mutex);
            m_index.insert_or_assign(key, entry);
            m_index_dirty = true;
        }
        // From here on no allocation is needed.
        committed = true;
        if (had_old_entry) m_retired_data_ranges.push_back({old_entry.first_sector, old_entry.sector_count});
        else group_it->second.push_back(key);
    } catch (...) {
        rollback();
        throw;
    }
    return true;
}

bool Region_File::flush() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return flush_locked();
}

bool Region_File::flush_locked() {
    if (!m_open || !m_index_dirty) return true;

    if (m_generation == UINT64_MAX || m_groups.size() > UINT32_MAX) return false;
    // Only touched spatial pages are serialized. Unchanged pages are shared by
    // both roots. A flat v1/v2 index is migrated on the first successful write.
    Pages next_pages = m_pages;
    std::vector<Free_Range> created, retired_pages;
    const size_t max_created = m_dirty_pages.size()+1;
    created.reserve(max_created);
    retired_pages.reserve(m_dirty_pages.size());
    m_uncertain_ranges.reserve(m_uncertain_ranges.size()+max_created);
    m_free_list.reserve(m_free_list.size()+max_created+m_backup_ranges.size()+m_uncertain_ranges.size());
    std::vector<Free_Range> next_backup;
    next_backup.reserve(m_retired_data_ranges.size()+max_created);
    bool header_attempted = false;
    const auto abandon = [&] {
        for (const auto& r : created) release_sectors_locked(r.first_sector, r.sector_count);
        return false;
    };
    const auto write_table = [&](const std::vector<uint8_t>& bytes, uint32_t& first) {
        const uint64_t sectors = (bytes.size() + uint64_t(k_sector_size)-1)/k_sector_size;
        if (!sectors || sectors > UINT32_MAX) return false;
        first = allocate_sectors_locked(static_cast<uint32_t>(sectors));
        if (!first) return false;
        created.push_back({first, static_cast<uint32_t>(sectors)});
        m_stream.seekp(static_cast<std::streamoff>(first)*k_sector_size);
        m_stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!m_stream) { m_stream.clear(); return false; }
        return true;
    };
    try {
        std::vector<uint8_t> table;
        for (const auto& group : m_dirty_pages) {
            const auto& keys = m_groups.at(group);
            if (keys.empty() || keys.size() > k_page_limit) return abandon();
            table.resize(keys.size()*k_index_entry_size);
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
            if(rust_storage_enabled()){
                std::array<Oc_Chunk_Storage_Entry_Row,k_page_limit> rows{};
                size_t i=0;
                for(const auto& key:keys){
                    const auto& entry=m_index.at(key);
                    rows[i++]={key.x,key.y,key.z,entry.first_sector,entry.sector_count,entry.payload_bytes,
                        entry.format,entry.checksum,uint32_t(entry.checksummed)|uint32_t(entry.procedural_cache)*2,
                        entry.optical_digest[0],entry.optical_digest[1],entry.optical_tag};
                }
                if(!oc_chunk_storage_write_entries(rows.data(),i,table.data(),table.size()))return abandon();
            }else
#endif
            {
                size_t i = 0;
                for (const auto& key : keys) {
                    const auto& entry = m_index.at(key);
                    auto* p = table.data() + i++*k_index_entry_size;
                    write_i32(p, key.x); write_i32(p+4, key.y); write_i32(p+8, key.z);
                    write_u32(p+12, entry.first_sector); write_u32(p+16, entry.sector_count);
                    write_u32(p+20, entry.payload_bytes);
                    write_u32(p+24, entry.format | (entry.checksummed ? checksum_flag : 0u) | (entry.procedural_cache ? procedural_flag : 0u));
                    write_u32(p+28, entry.checksum);
                    write_u64(p+32,entry.optical_digest[0]);write_u64(p+40,entry.optical_digest[1]);write_u64(p+48,entry.optical_tag);
                }
            }
            Page page{0, static_cast<uint32_t>(keys.size()), crc32(table.data(), table.size())};
            if (!write_table(table, page.first)) return abandon();
            if (auto old = m_pages.find(group); old != m_pages.end()) {
                retired_pages.push_back({old->second.first, (old->second.count*old->second.stride+k_sector_size-1)/k_sector_size});
            }
            next_pages[group] = page;
        }
        if (next_pages.size() != m_groups.size()) return abandon();
        table.resize(next_pages.size()*k_directory_entry_size);
#if defined(OPTICRAFT_RUST_CHUNK_STORAGE)
        if(rust_storage_enabled()){
            std::vector<Oc_Chunk_Storage_Directory_Row> rows;
            rows.reserve(next_pages.size());
            for(const auto& [key,page]:next_pages)
                rows.push_back({key.x,key.y,key.z,page.first,page.count,page.crc});
            if(!oc_chunk_storage_write_directory(rows.data(),rows.size(),table.data(),table.size()))return abandon();
        }else
#endif
        {
            size_t i = 0;
            for (const auto& [key, page] : next_pages) {
                auto* p = table.data() + i++*k_directory_entry_size;
                write_i32(p, key.x); write_i32(p+4, key.y); write_i32(p+8, key.z);
                write_u32(p+12, page.first); write_u32(p+16, page.count); write_u32(p+20, page.crc);
            }
        }
        uint32_t index_first_sector = 0;
        if (!write_table(table, index_first_sector) || !sync_locked()) return abandon();
        const uint32_t index_sectors = created.back().sector_count;
        const unsigned next_slot = 1 - m_header_slot;
        next_backup.insert(next_backup.end(), m_retired_data_ranges.begin(), m_retired_data_ranges.end());
        next_backup.insert(next_backup.end(), retired_pages.begin(), retired_pages.end());
        if (m_index_sector_count) next_backup.push_back({m_index_first_sector, m_index_sector_count});
        header_attempted = true;
        if (!write_header_locked(uint64_t(index_first_sector)*k_sector_size, static_cast<uint32_t>(next_pages.size()),
                                 m_generation+1, next_slot, crc32(table.data(), table.size())) || !sync_locked()) {
            // Do not recycle pages which may be reachable from the alternate header.
            m_uncertain_ranges.insert(m_uncertain_ranges.end(), created.begin(), created.end());
            m_stream.clear();
            return false;
        }
        for (const auto& range : m_backup_ranges) release_sectors_locked(range.first_sector, range.sector_count);
        for (const auto& range : m_uncertain_ranges) release_sectors_locked(range.first_sector, range.sector_count);
        m_uncertain_ranges.clear();
        m_backup_ranges.swap(next_backup);
        m_retired_data_ranges.clear();
        m_pages = std::move(next_pages);
        m_dirty_pages.clear();
        m_header_slot = next_slot;
        ++m_generation;

        m_index_first_sector = index_first_sector;
        m_index_sector_count = index_sectors;
        m_index_dirty = false;
        return true;
    } catch (...) {
        // Before the header write the new pages are unreachable. After an
        // attempted header write, keep their sectors reserved until a commit.
        if (header_attempted) m_uncertain_ranges.insert(m_uncertain_ranges.end(), created.begin(), created.end());
        else abandon();
        throw;
    }
}

size_t Region_File::get_chunk_count() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!open_locked()) return 0;
    return m_index.size();
}
