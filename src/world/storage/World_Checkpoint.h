#pragma once
#include <filesystem>
#include <functional>
#include <algorithm>
#include <array>
#include <vector>
#include <fstream>
#include <string>
#include <system_error>
#include <charconv>
#include <iomanip>
#include <future>
#include <chrono>
#include <mutex>
#include "world/storage/Checkpoint_Integrity.h"
#include "world/storage/Checkpoint_Region_Source.h"
#include "world/storage/Checkpoint_Sidecar_Capture.h"
#include "world/storage/Checkpoint_Publication_Lane.h"
#include "utils/profiling/Save_Phase_Trace.h"
#include "world/storage/Atomic_File.h"
#if defined(__linux__)
#include <sys/ioctl.h>
#include <linux/fs.h>
#endif
#ifndef _WIN32
#include <sys/file.h>
#else
#include <sys/locking.h>
#endif

// A checkpoint is an immutable copy of the serialized world, including region
// files from all dimensions. Gameplay writes only to work/. Publishing current
// is the sole commit point; current.backup mirrors only published records.
// A crash before publication discards work on reopen.
// Caller must stop ALL writes to work during commit (including async cache IO).
// Linux reflinks avoid copying unchanged data on supported filesystems. The
// portable fallback copies whole files; never use hardlinks for mutable files.
class World_Checkpoint {
    using Path = std::filesystem::path;
    Path root_;
    int lock_ = -1;
    mutable std::mutex diagnostic_mutex_;
    mutable std::optional<Checkpoint_Integrity::Digest> diagnostic_base_;
    mutable std::future<bool> background_; // lifecycle owner alone starts, polls and joins
    mutable Checkpoint_Publication_Lane publication_lane_;
    void set_diagnostic_base(std::optional<Checkpoint_Integrity::Digest> value) const {
        std::lock_guard lock(diagnostic_mutex_);
        diagnostic_base_=value;
    }
    Path staging() const { return store(root_)/"autosave-stage"; }
    static Path store(const Path& root) { return root / ".world_tx"; }
    static Path slot(const Path& root, int i) { return store(root) / (i == 0 ? "a" : "b"); }
    static bool has_metadata(const Path& dir) {
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(dir / "world.json", ec);
        if (ec || !std::filesystem::is_regular_file(status)) return false;
        return std::filesystem::file_size(dir / "world.json", ec) > 0 && !ec;
    }
    using Digest = Checkpoint_Integrity::Digest;
    struct Pointer {
        int active = -2; // -1 legacy/unpublished, -2 invalid, 0/1 slot
        std::optional<Digest> primary, previous;
        int version = 0;
        bool operator==(const Pointer&) const = default;
    };
    static uint64_t pointer_hash(const Pointer& p) noexcept {
        Checkpoint_Integrity::Hash h;
        h.number(3); h.number(static_cast<uint64_t>(p.active));
        for (const auto* d : {&p.primary, &p.previous}) {
            h.number(d->has_value());
            if (*d) { h.number((*d)->tree); h.number((*d)->metadata); }
        }
        return h.value();
    }
    static bool hex_digest(const std::string& str, uint64_t& out) {
        if (str.size()!=16) return false;
        const auto [end,ec]=std::from_chars(str.data(),str.data()+str.size(),out,16);
        return ec==std::errc{} && end==str.data()+str.size();
    }
    static Pointer read_pointer(const Path& path) {
        std::error_code ec;
        const auto status=std::filesystem::symlink_status(path,ec);
        if (status.type()==std::filesystem::file_type::not_found &&
            (!ec || ec==std::errc::no_such_file_or_directory)) return Pointer{-1,{},{}};
        if (ec || !std::filesystem::is_regular_file(status)) return {};
        // Bound parser memory even if a damaged pointer becomes a large file.
        if (std::filesystem::file_size(path,ec)>256 || ec) return {};
        std::ifstream in(path, std::ios::binary);
        std::string magic, extra;
        int i = -1;
        if (!(in >> magic >> i) || (i != 0 && i != 1)) return {};
        Pointer p{i,{},{}};
        if (magic=="OPTICRAFT_WORLD_TX_2" || magic=="OPTICRAFT_WORLD_TX_3") {
            p.version=magic=="OPTICRAFT_WORLD_TX_3" ? 3 : 2;
            std::string a,b,c,d; Digest active,prev;
            if (!(in>>a>>b>>c>>d) || !hex_digest(a,active.tree) || !hex_digest(b,active.metadata)) return {};
            p.primary=active;
            if (c!="-" || d!="-") {
                if (!hex_digest(c,prev.tree) || !hex_digest(d,prev.metadata)) return {};
                p.previous=prev;
            }
            if (p.version==3) {
                std::string checksum; uint64_t value;
                if (!(in>>checksum) || !hex_digest(checksum,value) || value!=pointer_hash(p)) return {};
            }
        } else if (magic=="OPTICRAFT_WORLD_TX_1") p.version=1;
        else return {};
        if ((in>>extra) || !in.eof() || in.bad()) return {};
        return p;
    }
    static Pointer current(const Path& root) {
        const auto primary=read_pointer(store(root)/"current");
        if (primary.active>=0) return primary;
        const auto backup=read_pointer(store(root)/"current.backup");
        if (backup.active>=0 && backup.version==3) return backup;
        if (primary.active!=-1 || backup.active!=-1) return {};
        // Never silently remigrate a stale legacy root after losing both pointers.
        // A first migration interrupted before publication also fails closed if
        // a slot already exists: manual salvage is safer than guessing.
        for (const auto* name : {"a", "b", "work", "uncommitted"}) {
            std::error_code ec;
            const auto st=std::filesystem::symlink_status(store(root)/name,ec);
            if (st.type()!=std::filesystem::file_type::not_found ||
                (ec && ec!=std::errc::no_such_file_or_directory)) return {};
        }
        return Pointer{-1,{},{}};
    }
    // The menu checks only world.json, not potentially gigabytes of regions.
    // Opening/committing a world always verifies the complete tree.
    static bool valid_slot(const Path& dir, const std::optional<Digest>& expected, bool full) {
        if (!has_metadata(dir)) return false;
        if (!expected) return !full || Checkpoint_Integrity::snapshot(dir).has_value();
        if (full) return Checkpoint_Integrity::snapshot(dir)==expected;
        return Checkpoint_Integrity::metadata(dir)==std::optional<uint64_t>{expected->metadata};
    }
    static int select(const Path& root,const Pointer& p,bool full) {
        if (p.active<0) return p.active;
        if (valid_slot(slot(root,p.active),p.primary,full)) return p.active;
        if (p.previous && valid_slot(slot(root,1-p.active),p.previous,full)) return 1-p.active;
        return -2;
    }
    static bool sync_copied_file(const Path& from,const Path& to,bool durable = true) {
        // Preserve the timestamp only as a cheap rejection hint for future
        // reuse. It never establishes equality; the bytes are still compared.
        std::error_code ec;
        const auto size=std::filesystem::file_size(from,ec);
        if (!ec && size>=64*1024) {
            const auto stamp=std::filesystem::last_write_time(from,ec);
            if (!ec) std::filesystem::last_write_time(to,stamp,ec);
        }
        return !durable || Durable_File::sync(to);
    }
    // Попытка клонирования без чтения полезной нагрузки. При отказе
    // не оставляем пустой файл, чтобы обычный путь мог создать его сам.
    static bool try_clone_file(const Path& from, const Path& to) {
#if defined(__linux__)
        const int src = ::open(from.c_str(), O_RDONLY | O_CLOEXEC);
        if (src < 0) return false;
        const int dst = ::open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (dst < 0) { ::close(src); return false; }
        const bool cloned = ::ioctl(dst, FICLONE, src) == 0;
        ::close(src);
        ::close(dst);
        if (!cloned) {
            std::error_code ec;
            std::filesystem::remove(to, ec);
        }
        return cloned;
#else
        (void)from; (void)to;
        return false;
#endif
    }
    static bool copy_file_synced(const Path& from, const Path& to,bool durable = true) {
        if (try_clone_file(from,to)) return sync_copied_file(from,to,durable);
        std::error_code ec;
        return std::filesystem::copy_file(from, to, ec) && !ec && sync_copied_file(from,to,durable);
    }
    // Compare actual bytes, never timestamps or only file sizes. Keep files
    // independent of work/ (hardlinks would violate snapshot immutability).
    static bool same_large_file(const Path& from, const Path& to) {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(to,ec)) || ec) return false;
        const auto size=fs::file_size(from,ec);
        if (ec || size<64*1024) return false;
        if (fs::file_size(to,ec)!=size || ec || fs::hard_link_count(to,ec)!=1 || ec) return false;
        const auto stamp=fs::last_write_time(from,ec);
        if (ec || fs::last_write_time(to,ec)!=stamp || ec) return false;
        std::ifstream a(from,std::ios::binary), b(to,std::ios::binary);
        if (!a || !b) return false;
        std::array<char,64*1024> x,y;
        auto left=size;
        while (left) {
            const auto n=static_cast<std::streamsize>(std::min<uintmax_t>(left,x.size()));
            if (!a.read(x.data(),n) || !b.read(y.data(),n) ||
                !std::equal(x.data(),x.data()+n,y.data())) return false;
            left-=static_cast<uintmax_t>(n);
        }
        return a.peek()==std::char_traits<char>::eof() && a.eof() && !a.bad() &&
               b.peek()==std::char_traits<char>::eof() && b.eof() && !b.bad();
    }
    static bool absent(const std::filesystem::file_status& st, const std::error_code& ec) {
        return st.type()==std::filesystem::file_type::not_found &&
               (!ec || ec==std::errc::no_such_file_or_directory);
    }
    static bool excluded(const Path& name, bool legacy) {
        return (legacy && name==".world_tx") || name.extension()==".tmp";
    }
    // Only the inactive slot may be reconciled in place. The active revision
    // stays immutable, and the final destination fingerprint is still computed
    // from disk before publication. Never write through existing links.
    static bool copy_tree(const Path& from, const Path& to, bool legacy = false,
                          bool reuse = false, bool top = true, bool durable = true,
                          const Checkpoint_Region_Sources* deferred_regions = nullptr,
                          const Path& relative = {},const Path* skip_file=nullptr,const Path* skip_positions=nullptr,
                          std::span<const Checkpoint_Sidecar_Capture::File> skip_sidecars={}) {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::is_directory(fs::symlink_status(from,ec)) || ec) return false;
        if (reuse) {
            const auto st=fs::symlink_status(to,ec);
            if (absent(st,ec)) ec.clear();
            else if (ec) return false;
            else if (!fs::is_directory(st)) {
                fs::remove_all(to,ec);
                if (ec) return false;
            }
            fs::create_directory(to,ec);
            if (ec) return false;
            // Remove stale entries, including temporary files. Gather names
            // first: mutating a directory during iteration is unspecified.
            std::vector<Path> stale;
            fs::directory_iterator it(to,ec),end;
            if (ec) return false;
            for (;it!=end;it.increment(ec)) {
                if (ec) return false;
                const auto name=it->path().filename();
                const auto src=fs::symlink_status(from/name,ec);
                const bool missing=absent(src,ec);
                if (missing) ec.clear();
                else if (ec) return false;
                if (missing || excluded(name,legacy)) stale.push_back(it->path());
            }
            if (ec) return false;
            for (const auto& path:stale) { fs::remove_all(path,ec); if (ec) return false; }
        } else if (!fs::create_directory(to,ec) || ec) return false;
        fs::directory_iterator it(from, ec), end;
        if (ec) return false;
        for (; it != end; it.increment(ec)) {
            if (ec) return false;
            const auto name = it->path().filename();
            if (excluded(name,legacy)) continue;
            const auto status = it->symlink_status(ec);
            if (ec) return false;
            const auto child = (deferred_regions||skip_file||skip_positions||!skip_sidecars.empty()) ? relative/name : Path{};
            if((skip_file&&child==*skip_file)||(skip_positions&&child==*skip_positions)||Checkpoint_Sidecar_Capture::skip_deferred_sidecar(child,skip_sidecars)){if(!fs::is_regular_file(status))return false;continue;}
            if (fs::is_directory(status)) {
                if (!copy_tree(it->path(),to/name,false,reuse,false,durable,deferred_regions,child,skip_file,skip_positions,skip_sidecars)) return false;
            } else if (fs::is_regular_file(status)) {
                if (deferred_regions && deferred_regions->contains(child)) continue;
                if (reuse && same_large_file(it->path(),to/name)) {
                    // A previous failed save may have left this file behind.
                    // Matching bytes alone do not establish durability.
                    if (!Durable_File::sync(to/name)) return false;
                } else {
                    if (reuse) { fs::remove_all(to/name,ec); if (ec) return false; }
                    if (!copy_file_synced(it->path(),to/name,durable)) return false;
                }
            } else return false; // no symlinks or special devices in a world snapshot
        }
        // Each directory is synced once, after its entries and child trees.
        // Only the root additionally needs to persist its entry in .world_tx.
        return !ec && (!durable || (Durable_File::sync_parent(to/".") && (!top || Durable_File::sync_parent(to))));
    }
    static bool sync_staged_tree(const Path& directory) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::directory_iterator it(directory,ec),end;
        if (ec) return false;
        for (; it!=end; it.increment(ec)) {
            if (ec) return false;
            const auto status = it->symlink_status(ec);
            if (ec) return false;
            if (fs::is_directory(status)) {
                if (!sync_staged_tree(it->path())) return false;
            } else if (!fs::is_regular_file(status) || !Durable_File::sync(it->path())) return false;
        }
        return !ec && Durable_File::sync_parent(directory/".");
    }
    bool acquire(const Path& root) {
        std::error_code ec;
        std::filesystem::create_directories(store(root), ec);
        if (ec || !Durable_File::sync_parent(store(root))) return false;
        root_ = root; // perform potentially throwing path assignment before locking
        const auto path = store(root)/"session.lock";
#ifdef _WIN32
        lock_ = ::_wopen(path.c_str(), _O_RDWR | _O_CREAT | _O_BINARY, 0600);
        if (lock_ < 0) return false;
        if (::_locking(lock_, _LK_NBLCK, 1) != 0) { ::_close(lock_); lock_=-1; return false; }
#else
        lock_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (lock_ < 0) return false;
        if (::flock(lock_, LOCK_EX | LOCK_NB) != 0) { ::close(lock_); lock_=-1; return false; }
#endif
        return true;
    }
    static bool write_pointer(const Path& path, const Pointer& p) {
        return Atomic_File::replace(path, [&](std::ostream& out) {
            out << "OPTICRAFT_WORLD_TX_3 " << p.active << ' ' << std::hex << std::setfill('0')
                << std::setw(16) << p.primary->tree << ' ' << std::setw(16) << p.primary->metadata << ' ';
            if (p.previous) out << std::setw(16) << p.previous->tree << ' ' << std::setw(16) << p.previous->metadata;
            else out << "- -";
            out << ' ' << std::setw(16) << pointer_hash(p) << '\n';
        });
    }
    // Restore redundancy before recycling either slot. The authoritative
    // pointer is written first, so repair never overwrites the only good copy.
    bool ensure_mirror(Pointer p, int selected) const {
        if (!p.primary) p.primary=Checkpoint_Integrity::snapshot(slot(root_,selected));
        if (!p.primary) return false;
        p.version=3;
        const auto primary=store(root_)/"current", backup=store(root_)/"current.backup";
        if (read_pointer(primary)!=p && !write_pointer(primary,p)) return false;
        if (read_pointer(backup)!=p && !write_pointer(backup,p)) return false;
        return true;
    }
    bool publish(int i, const Digest& digest, const std::optional<Digest>& previous) const {
        const Pointer p{i,digest,previous,3};
        // Never put an unpublished revision into the backup. If mirroring fails
        // after current was published, report an unconfirmed save and repair
        // from current before any subsequent slot recycling.
        return write_pointer(store(root_)/"current",p) &&
               write_pointer(store(root_)/"current.backup",p);
    }
    bool replace_slot(const Path& source, int i, bool legacy = false,
                      const std::optional<Digest>& previous = {}) const {
        std::error_code ec;
        if (!has_metadata(source)) return false;
        const auto target = slot(root_,i);
        if (legacy) std::filesystem::remove_all(target,ec);
        if (ec || !copy_tree(source,target,legacy,!legacy)) return false;
        const auto digest=Checkpoint_Integrity::snapshot(target);
        if(!digest||!publish(i,*digest,previous))return false;
        set_diagnostic_base(digest);
        return true;
    }
    bool install_staged_slot(const Path& source, int inactive, const Digest& previous) const {
        // Снимок уже принадлежит фоновому потоку. Переносим весь каталог
        // вместо второй копии региона. Активный слот не трогаем до publish().
        if (!sync_staged_tree(source)) return false;
        const auto digest = Checkpoint_Integrity::snapshot(source);
        if (!digest) return false;
        const auto target = slot(root_,inactive);
        std::error_code ec;
        std::filesystem::remove_all(target,ec);
        if (ec) return false;
        std::filesystem::rename(source,target,ec);
        if (ec || !Durable_File::sync_parent(target) || !publish(inactive,*digest,previous)) return false;
        set_diagnostic_base(digest);
        return true;
    }
public:
    World_Checkpoint() = default;
    World_Checkpoint(const World_Checkpoint&) = delete;
    World_Checkpoint& operator=(const World_Checkpoint&) = delete;
    ~World_Checkpoint() { close(); }
    void close() {
        wait_background(); // never release the world lock while publication is in flight
        publication_lane_.stop();
        if (lock_ >= 0) {
#ifdef _WIN32
            ::_close(lock_);
#else
            ::close(lock_);
#endif
        }
        lock_ = -1;
        root_.clear();
        set_diagnostic_base(std::nullopt);
    }
    // Read-only menu lookup; never exposes an uncommitted work/ directory.
    static Path metadata(const Path& root) {
        try {
            const int i = select(root,current(root),false);
            if (i == -2) return {};
            return (i == -1 ? root : slot(root,i))/"world.json";
        } catch (...) { return {}; }
    }
    Path working() const { return store(root_)/"work"; }
    const Path& root_path() const noexcept{return root_;}
    // Clean close only: call after every gameplay writer has stopped. Never
    // discard a work tree when closing after a failed save.
    void retire_work() const {
        if (lock_ < 0) return;
        std::error_code ec;
        std::filesystem::remove_all(working(), ec);
        if (ec) LOG_WARN("Checkpoint: could not retire work tree: " + ec.message());
    }
    bool open(const Path& root) {
        if (lock_ >= 0) return false;
        try {
            if (!acquire(root)) { close(); return false; }
            auto p = current(root_);
            int i = select(root_,p,true);
            if (i == -1) {
                std::error_code ec;
                if (!std::filesystem::is_regular_file(root_/"world.json", ec) || ec || !replace_slot(root_,0,true)) {
                    close(); return false;
                }
                p = current(root_);
                i = select(root_,p,true);
            }
            if (i >= 0 && restore_work(i,p)) {
                // Thread creation belongs to world opening, not the autosave
                // pause. If resources are unavailable keep the old safe path.
                const char* worker=std::getenv("OPTICRAFT_AUTOSAVE_PERSISTENT_WORKER");
                if(!worker||worker[0]!='0')(void)publication_lane_.start();
                return true;
            }
            close(); return false;
        } catch (...) { close(); return false; }
    }
    // Восстановление в открытой сессии. Никогда не отпускаем session.lock
    // между отбрасыванием рабочей копии и проверкой исходной ревизии.
    bool restore_current(const Digest& expected) {
        if (lock_ < 0) return false;
        wait_background();
        try {
            const auto pointer=current(root_);
            const int selected=select(root_,pointer,true);
            if (selected<0 || (selected==pointer.active?pointer.primary:pointer.previous)!=expected) return false;
            set_diagnostic_base(std::nullopt);
            return restore_work(selected,pointer);
        } catch (...) { return false; }
    }
    // Identity of the actual loaded/last confirmed revision, cached from
    // existing checkpoint validation. No additional scan on the gameplay path.
    std::optional<Digest> diagnostic_base() const noexcept {
        std::lock_guard lock(diagnostic_mutex_);
        return lock_>=0?diagnostic_base_:std::nullopt;
    }
    // Owner-only API. Capture must be called under the same write barrier as commit().
    // The staging tree is never a recovery candidate, and never shares mutable hardlinks.
    bool background_pending() const noexcept { return background_.valid(); }
    std::optional<bool> poll_background() const {
        if (!background_.valid() || background_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return std::nullopt;
        return wait_background();
    }
    std::optional<bool> wait_background() const {
        if (!background_.valid()) return std::nullopt;
        try { return background_.get(); } catch (...) { return false; }
    }
    bool start_background(Checkpoint_Region_Sources regions,
            std::optional<Checkpoint_Sidecar_Capture::File> map_override={},
            std::optional<Checkpoint_Sidecar_Capture::File> positions_override={},
            std::vector<Checkpoint_Sidecar_Capture::File> sidecar_overrides={},
            std::function<bool(const Path&)> region_overlay={}) const {
        if (lock_<0 || background_.valid()) return false;
        const auto stage=staging();
        try {
            Save_Phase_Trace::Timer trace("org_save_stage_detail",1);
            std::error_code ec;
            if(!has_metadata(working()))return false;
            const char* flag=std::getenv("OPTICRAFT_AUTOSAVE_RAM_CAPTURE");
            using namespace Checkpoint_Sidecar_Capture;
            Limits limits;
            if(map_override){
                if(!Minimap_Tile_Bytes::valid_relative(map_override->relative)||!Minimap_Tile_Bytes::valid(map_override->data)||
                   map_override->data.size()>limits.map_bytes)return false;
                limits.map_bytes-=map_override->data.size();
                const auto pathBytes=map_override->relative.native().size()*sizeof(Path::value_type);
                if(!limits.entries||pathBytes>limits.path_bytes)return false;
                --limits.entries;limits.path_bytes-=pathBytes;
            }
            if(positions_override){
                if(!valid_position_override(*positions_override)||positions_override->data.size()>limits.bytes)return false;
                limits.bytes-=positions_override->data.size();
                const auto pathBytes=positions_override->relative.native().size()*sizeof(Path::value_type);
                if(!limits.entries||pathBytes>limits.path_bytes)return false;
                --limits.entries;limits.path_bytes-=pathBytes;
            }
            if(!valid_deferred_sidecars(sidecar_overrides))return false;
            for(const auto& file:sidecar_overrides){
                const auto pathBytes=file.relative.native().size()*sizeof(Path::value_type);
                if(file.data.size()>limits.bytes||!limits.entries||pathBytes>limits.path_bytes)return false;
                limits.bytes-=file.data.size();--limits.entries;limits.path_bytes-=pathBytes;
            }
            auto sidecars=(!flag||flag[0]!='0')?
                Checkpoint_Sidecar_Capture::capture(working(),regions,limits,
                    map_override?&map_override->relative:nullptr,positions_override?&positions_override->relative:nullptr,sidecar_overrides):
                std::optional<Checkpoint_Sidecar_Capture::Snapshot>{};
            if(sidecars&&map_override){sidecars->bytes+=map_override->data.size();
                sidecars->files.push_back(std::move(*map_override));map_override.reset();}
            if(sidecars&&positions_override){sidecars->bytes+=positions_override->data.size();
                sidecars->files.push_back(std::move(*positions_override));positions_override.reset();}
            if(sidecars){
                for(auto& file:sidecar_overrides){sidecars->bytes+=file.data.size();sidecars->files.push_back(std::move(file));}
                sidecar_overrides.clear();
            }
            trace.mark(1,sidecars?sidecars->files.size():0,sidecars?sidecars->bytes:0);
            if(!sidecars){
                // Legacy or larger snapshots retain the original synchronous
                // staging and optional efficient reflink path.
                std::filesystem::remove_all(stage,ec);
                if (ec || !copy_tree(working(),stage,false,false,true,false,&regions,{},map_override?&map_override->relative:nullptr,
                                     positions_override?&positions_override->relative:nullptr,sidecar_overrides)) {
                    std::filesystem::remove_all(stage,ec);
                    return false;
                }
                trace.mark(2);
                for (auto it=regions.begin(); it!=regions.end();) {
                    if (try_clone_file(working()/it->first,stage/it->first)) it=regions.erase(it);
                    else ++it;
                }
                trace.mark(3,regions.size());
            }
            // RAM snapshot contains exact bytes (not hardlinks or late reads).
            // Do not try a potentially blocking region reflink on this path:
            // the existing captured header + sector pin permits background copy.
            auto publish=[this,stage,regions=std::move(regions),sidecars=std::move(sidecars),map_override=std::move(map_override),
                          positions_override=std::move(positions_override),sidecar_overrides=std::move(sidecar_overrides),region_overlay=std::move(region_overlay)]() mutable {
                bool ok = false;
                try {
                    ok=!sidecars||Checkpoint_Sidecar_Capture::materialize(stage,*sidecars);
                    sidecars.reset();
                    if(ok&&map_override)ok=Checkpoint_Sidecar_Capture::materialize_file(stage,*map_override);
                    map_override.reset();
                    if(ok&&positions_override)ok=Checkpoint_Sidecar_Capture::materialize_file(stage,*positions_override);
                    positions_override.reset();
                    for(const auto& file:sidecar_overrides)if(ok)ok=Checkpoint_Sidecar_Capture::materialize_file(stage,file);
                    sidecar_overrides.clear();
                    std::vector<char> buffer;
                    if (ok&&!regions.empty()) buffer.resize(1024 * 1024);
                    while (!regions.empty() && ok) {
                        auto current = regions.extract(regions.begin());
                        ok = current.mapped().copy_to(stage/current.key(),buffer);
                        // Секторы этого региона сразу можно использовать снова.
                    }
                    regions.clear();
                    if(ok&&region_overlay)ok=region_overlay(stage);
                    region_overlay={};
                    if (ok) ok = commit_from(stage, true);
                } catch (...) { regions.clear(); ok = false; }
                std::error_code cleanup;
                std::filesystem::remove_all(stage,cleanup);
                return ok;
            };
            const bool persistent=publication_lane_.available();
            background_=persistent?publication_lane_.submit(std::move(publish)):
                std::async(std::launch::async,std::move(publish));
            trace.mark(4,persistent);
            return true;
        } catch (...) {
            std::error_code ec;
            std::filesystem::remove_all(stage,ec);
            return false;
        }
    }
    bool commit() const {
        wait_background(); // serialize explicit saves behind any older autosave
        return commit_from(working());
    }
private:
    bool restore_work(int selected,const Pointer& pointer) {
        const bool recovered_pointer=read_pointer(store(root_)/"current").active<0;
        if (!ensure_mirror(pointer,selected)) return false;
        const auto upgraded=current(root_);
        if (recovered_pointer) {
            try { LOG_WARN("Checkpoint: restored pointer from verified backup; latest unconfirmed revision may be unavailable"); } catch (...) {}
        }
        std::error_code ec;
        // Не удаляем работу неудавшегося перехода: она может пригодиться
        // для ручного восстановления. Новый work берём только из слота.
        if (std::filesystem::exists(working(),ec) && !ec) {
            Path abandoned=store(root_)/"uncommitted";
            for (unsigned n=1; std::filesystem::exists(abandoned,ec) && !ec; ++n)
                abandoned=store(root_)/("uncommitted-"+std::to_string(n));
            if (!ec) std::filesystem::rename(working(),abandoned,ec);
            if (ec || !Durable_File::sync_parent(abandoned)) return false;
        }
        const auto expected=selected==upgraded.active?upgraded.primary:upgraded.previous;
        if (ec || !copy_tree(slot(root_,selected),working()) || !valid_slot(working(),expected,true)) return false;
        set_diagnostic_base(expected);
        if (selected!=upgraded.active) {
            try { LOG_WARN("Checkpoint: restored previous verified revision; latest snapshot failed integrity checks"); } catch (...) {}
        }
        return true;
    }
    bool commit_from(const Path& source, bool owns_staged_tree = false) const {
        try {
            if (lock_ < 0) return false;
            set_diagnostic_base(std::nullopt); // publication failure may leave the visible pointer uncertain
            const auto p = current(root_);
            const int i = select(root_,p,true);
            if (i < 0) return false;
            // Bind fallback to this exact committed revision. A partially
            // overwritten peer must never be mistaken for a published backup.
            auto previous = i==p.active ? p.primary : p.previous;
            if (!previous) previous=Checkpoint_Integrity::snapshot(slot(root_,i));
            if (!previous || !ensure_mirror(p,i)) return false;
            // If the previous publish reported a directory-sync failure, establish
            // durability of whichever pointer is visible before recycling its peer.
            if (!Durable_File::sync_parent(store(root_)/"current")) return false;
            return owns_staged_tree ? install_staged_slot(source,1-i,*previous)
                                    : replace_slot(source,1-i,false,previous);
        } catch (...) { return false; }
    }
};
