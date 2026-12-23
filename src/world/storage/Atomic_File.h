#pragma once
#include <filesystem>
#include <fstream>
#include <system_error>
#include <cstdlib>
#include <type_traits>
#if defined(__linux__) && __has_include(<linux/openat2.h>)
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include "world/storage/Deferred_Small_File.h"
#include "utils/profiling/Mesh_Trace.h"
#include "utils/logging/Logger.h"
#include "world/storage/Durable_File.h"

// Single-file replacement with file sync before rename and parent sync on POSIX.
// Does not promise a multi-file transaction or protection from failing hardware.
// All writers of a given path must be serialized by the caller.
namespace Atomic_File {
// Only the private, disposable working tree of an already parked background
// checkpoint may skip individual syncs. start_background captures its bytes;
// commit_from independently syncs the entire staged tree before publishing.
// Manual saves and all other threads/paths retain durable replacement.
inline thread_local const std::filesystem::path* staged_root=nullptr;
class Deferred_Work_Staging {
    std::filesystem::path root_;
    const std::filesystem::path* previous_;
public:
    explicit Deferred_Work_Staging(const std::filesystem::path& work,
                                   bool enabled=true)
        :previous_(staged_root){
        const char* flag=std::getenv("OPTICRAFT_AUTOSAVE_STAGED_SYNC");
        if(enabled&&(!flag||flag[0]!='0')&&!work.empty()){
            std::error_code ec;
            root_=std::filesystem::weakly_canonical(work,ec);
            staged_root=ec?nullptr:&root_;
        }else staged_root=nullptr;
    }
    ~Deferred_Work_Staging(){staged_root=previous_;}
    Deferred_Work_Staging(const Deferred_Work_Staging&)=delete;
    Deferred_Work_Staging& operator=(const Deferred_Work_Staging&)=delete;
};
inline bool contained_in_staging(const std::filesystem::path& absolute){
    const auto relative=absolute.lexically_relative(*staged_root);
    return !relative.empty()&&relative!="."&&*relative.begin()!="..";
}
inline bool deferred_for(const std::filesystem::path& target){
    if(!staged_root||target.extension()==".tmp")return false;
    const auto requested_parent=target.has_parent_path()?target.parent_path():std::filesystem::path(".");
#if defined(__linux__) && defined(SYS_openat2) && defined(RESOLVE_NO_SYMLINKS) && defined(O_PATH)
    static const bool direct_enabled=[]{
        const char* flag=std::getenv("OPTICRAFT_AUTOSAVE_STAGING_PATH_FD");
        return !flag||flag[0]!='0';
    }();
    // Resolve the whole existing directory in one syscall, without trusting a
    // cached directory identity. A symlink or unsupported path takes the
    // original canonicalization path (including symlinks resolving inside).
    if(direct_enabled){
        std::error_code abs_ec;
        const auto absolute_parent=requested_parent.is_absolute()?requested_parent:
            std::filesystem::absolute(requested_parent,abs_ec);
        if(!abs_ec&&absolute_parent.is_absolute()&&
           absolute_parent==absolute_parent.lexically_normal()&&
           contained_in_staging(absolute_parent/target.filename())){
            struct open_how how{};
            how.flags=O_PATH|O_DIRECTORY|O_CLOEXEC;
            how.resolve=RESOLVE_NO_SYMLINKS;
            const long fd=::syscall(SYS_openat2,AT_FDCWD,absolute_parent.c_str(),&how,sizeof(how));
            if(fd>=0){::close(static_cast<int>(fd));return true;}
        }
    }
#endif
    std::error_code ec;
    const auto parent=std::filesystem::weakly_canonical(requested_parent,ec);
    return !ec&&contained_in_staging(parent/target.filename());
}
template<class Write>
bool replace(const std::filesystem::path& target, Write&& write,bool compare_small=true,
             std::optional<std::vector<char>>* captured=nullptr,size_t capture_limit=0) {
    // The optional output is solely for explicitly enumerated, always
    // regenerated checkpoint sidecars. The caller must publish its bytes.
    if(captured)captured->reset();
    try {
        // Exact no-op replacement is safe only inside the disposable work
        // staging scope; blocking/manual writes retain full synchronization.
        if constexpr(std::is_invocable_v<Write&,std::ostream&>){
            static const bool small_enabled=[]{
                const char* flag=std::getenv("OPTICRAFT_AUTOSAVE_SMALL_FILES");
                return !flag||flag[0]!='0';
            }();
            if(staged_root&&compare_small&&small_enabled&&deferred_for(target)){
                Deferred_Small_File::Buffer buffer(target);
                std::ostream out(&buffer);
                write(out);out.flush();
                if(!out)return false;
                if(captured&&buffer.capture_if_bounded(*captured,capture_limit)){
                    Mesh_Trace::event("org_save_sidecar_memory",(*captured)->size());
                    return true;
                }
                bool unchanged=false,spilled=false;size_t bytes=0;
                const bool ok=buffer.finish(unchanged,spilled,bytes);
                Mesh_Trace::event("org_save_sidecar_fast",unchanged,spilled,bytes,ok);
                if(!ok)LOG_ERROR("Snapshot replacement failed: "+target.string());
                return ok;
            }
        }
        std::error_code ec;
        if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) { LOG_ERROR("Snapshot directory: " + ec.message()); return false; }
        auto temp = target;
        temp += ".tmp";
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) { LOG_ERROR("Snapshot open failed: " + temp.string()); return false; }
        write(out);
        out.flush();
        out.close();
        if (!out) { LOG_ERROR("Snapshot write failed: " + temp.string()); return false; }
        const bool deferred=deferred_for(target);
        if (!deferred && !Durable_File::sync(temp)) { LOG_ERROR("Snapshot sync failed: " + temp.string()); return false; }
        std::filesystem::rename(temp, target, ec);
        if (ec) { LOG_ERROR("Snapshot replacement failed: " + target.string() + ": " + ec.message()); return false; }
        if (!deferred && !Durable_File::sync_parent(target)) { LOG_ERROR("Snapshot directory sync failed: " + target.string()); return false; }
        return true;
    } catch (...) {
        // The writer may allocate or throw while serializing. The old target
        // remains authoritative until rename; never let an exception escape
        // the save boundary (including diagnostic formatting/stream errors).
        return false;
    }
}
}
