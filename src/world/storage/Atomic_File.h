#pragma once
#include <filesystem>
#include <fstream>
#include <system_error>
#include "utils/logging/Logger.h"
#include "world/storage/Durable_File.h"

// Single-file replacement with file sync before rename and parent sync on POSIX.
// Does not promise a multi-file transaction or protection from failing hardware.
// All writers of a given path must be serialized by the caller.
namespace Atomic_File {
template<class Write>
bool replace(const std::filesystem::path& target, Write&& write) {
    try {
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
        if (!Durable_File::sync(temp)) { LOG_ERROR("Snapshot sync failed: " + temp.string()); return false; }
        std::filesystem::rename(temp, target, ec);
        if (ec) { LOG_ERROR("Snapshot replacement failed: " + target.string() + ": " + ec.message()); return false; }
        if (!Durable_File::sync_parent(target)) { LOG_ERROR("Snapshot directory sync failed: " + target.string()); return false; }
        return true;
    } catch (...) {
        // The writer may allocate or throw while serializing. The old target
        // remains authoritative until rename; never let an exception escape
        // the save boundary (including diagnostic formatting/stream errors).
        return false;
    }
}
}
