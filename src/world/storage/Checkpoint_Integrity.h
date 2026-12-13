#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>
#include <string>
// Reuse the xxHash implementation already bundled in the project (BSD-2-Clause).
#ifndef XXH_INLINE_ALL
#define XXH_INLINE_ALL
#define OC_UNDEF_XXH_INLINE_ALL
#endif
#include "../../../external/tracy/server/tracy_xxhash.h"
#ifdef OC_UNDEF_XXH_INLINE_ALL
#undef XXH_INLINE_ALL
#undef OC_UNDEF_XXH_INLINE_ALL
#endif

// Deterministic, framed XXH64 fingerprint of the exact snapshot tree.
// Detects accidental corruption, not adversarial modifications. Directory
// entries, names, sizes and file bytes are covered; timestamps are not.
namespace Checkpoint_Integrity {
namespace fs = std::filesystem;
struct Digest {
    uint64_t tree = 0, metadata = 0;
    bool operator==(const Digest&) const = default;
};
struct Hash {
    XXH64_state_t state;
    Hash() noexcept { XXH64_reset(&state,0); }
    void bytes(const void* ptr, size_t n) noexcept { XXH64_update(&state,ptr,n); }
    void number(uint64_t n) noexcept {
        std::array<unsigned char,8> data{};
        for (unsigned i=0;i<8;++i) data[i]=static_cast<unsigned char>(n >> (i*8));
        bytes(data.data(),data.size());
    }
    uint64_t value() const noexcept { return XXH64_digest(&state); }
};
inline bool file(const fs::path& path, Hash& hash) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec) return false;
    const auto size=fs::file_size(path,ec);
    if (ec || size>UINT64_MAX) return false;
    hash.number(static_cast<uint64_t>(size));
    std::ifstream in(path,std::ios::binary);
    if (!in) return false;
    std::array<char,64*1024> buf;
    uintmax_t left=size;
    while (left) {
        const auto n=static_cast<std::streamsize>(std::min<uintmax_t>(left,buf.size()));
        if (!in.read(buf.data(),n)) return false;
        hash.bytes(buf.data(),static_cast<size_t>(n));
        left-=static_cast<uintmax_t>(n);
    }
    // Reject truncation/growth during scan. Snapshot writers must be frozen.
    return in.peek()==std::char_traits<char>::eof() && in.eof() && !in.bad();
}
inline std::optional<uint64_t> metadata(const fs::path& root) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(root,ec)) || ec) return {};
    Hash h;
    if (!file(root/"world.json",h)) return {};
    return h.value();
}
inline bool walk(const fs::path& root, const fs::path& dir, Hash& h, uint64_t& meta) {
    std::error_code ec;
    std::vector<fs::directory_entry> entries;
    fs::directory_iterator it(dir,ec),end;
    if (ec) return false;
    for (;it!=end;it.increment(ec)) { if (ec) return false; entries.push_back(*it); }
    if (ec) return false;
    std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.path().filename().generic_u8string()<b.path().filename().generic_u8string();});
    h.number(entries.size());
    for (const auto& e:entries) {
        const auto name=e.path().filename().generic_u8string();
        h.number(name.size()); h.bytes(name.data(),name.size());
        const auto status=e.symlink_status(ec);
        if (ec) return false;
        if (fs::is_directory(status)) {
            h.number(1);
            if (!walk(root,e.path(),h,meta)) return false;
        } else if (fs::is_regular_file(status)) {
            h.number(2);
            Hash content;
            if (!file(e.path(),content)) return false;
            h.number(content.value());
            if (dir==root && e.path().filename()=="world.json") meta=content.value();
        } else return false;
    }
    return true;
}
inline std::optional<Digest> snapshot(const fs::path& root) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(root,ec)) || ec) return {};
    const auto mp=root/"world.json";
    if (!fs::is_regular_file(fs::symlink_status(mp,ec)) || ec || fs::file_size(mp,ec)==0 || ec) return {};
    Hash h; uint64_t meta=0;
    if (!walk(root,root,h,meta)) return {};
    return Digest{h.value(),meta};
}
}
