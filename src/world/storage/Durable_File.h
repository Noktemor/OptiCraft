#pragma once
#include <filesystem>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif

// The caller must flush/close any C++ stream first and serialize access to the path.
// POSIX fsync includes the file's data and metadata; directory fsync persists rename.
namespace Durable_File {
inline bool sync(const std::filesystem::path& path) {
#ifdef _WIN32
    const int fd = ::_wopen(path.c_str(), _O_RDWR | _O_BINARY);
    if (fd < 0) return false;
    const bool ok = ::_commit(fd) == 0;
    ::_close(fd);
#else
    const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    int result;
    do { result = ::fsync(fd); } while (result < 0 && errno == EINTR);
    const bool ok = result == 0;
    ::close(fd);
#endif
    return ok;
}
inline bool sync_parent(const std::filesystem::path& path) {
#ifdef _WIN32
    // No portable equivalent of POSIX directory fsync; _commit covers file data.
    (void)path;
    return true;
#else
    const auto parent = path.parent_path().empty() ? std::filesystem::path(".") : path.parent_path();
    const int fd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    int result;
    do { result = ::fsync(fd); } while (result < 0 && errno == EINTR);
    const bool ok = result == 0;
    ::close(fd);
    return ok;
#endif
}
}
