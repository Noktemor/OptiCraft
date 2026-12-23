#pragma once

#include "utils/configs/Config_World.h"
#include "world/storage/Atomic_File.h"

#include <glm/glm.hpp>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>

namespace Cold_Family_Save {
inline constexpr char filename[] = "cold_families.bin";
inline constexpr std::string_view magic = "OC_COLD1";
inline constexpr std::size_t max_records = 4096;
inline constexpr float hp_limit = 64.f; // the actor owner checks its narrower species/slot cap
inline constexpr float horizontal_limit = 8'000'000.f; // single-voxel float resolution

struct Member {
    glm::vec3 position{};
    float yaw = 0.f;
    float hp = 0.f;
    bool operator==(const Member&) const = default;
};
struct Record {
    std::uint64_t id = 0;
    glm::vec3 anchor{};
    std::optional<Member> adult, calf;
    bool operator==(const Record&) const = default;
};

inline bool valid_position(glm::vec3 p) noexcept {
    return std::isfinite(p.x) && std::abs(p.x) <= horizontal_limit &&
           std::isfinite(p.z) && std::abs(p.z) <= horizontal_limit &&
           std::isfinite(p.y) && p.y >= Config::world_min_y && p.y <= Config::world_max_y;
}
inline bool valid(const Record& r) noexcept {
    const auto valid_member = [](const std::optional<Member>& m) {
        return !m || (valid_position(m->position) && std::isfinite(m->yaw) &&
                      std::isfinite(m->hp) && m->hp > 0.f && m->hp <= hp_limit);
    };
    return r.id != 0 && valid_position(r.anchor) && (r.adult || r.calf) &&
           valid_member(r.adult) && valid_member(r.calf);
}

namespace detail {
static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
template<class UInt>
inline bool get(std::istream& in, UInt& out) {
    std::array<unsigned char,sizeof(UInt)> bytes{};
    if (!in.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
    out = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) out |= UInt(UInt(bytes[i]) << (8*i));
    return true;
}
template<class UInt>
inline void put(std::ostream& out, UInt value) {
    std::array<unsigned char,sizeof(UInt)> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<unsigned char>(value >> (8*i));
    out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}
inline bool get_float(std::istream& in, float& out) {
    std::uint32_t raw = 0;
    if (!get(in, raw)) return false;
    out = std::bit_cast<float>(raw);
    return true;
}
inline bool get_pos(std::istream& in, glm::vec3& out) {
    return get_float(in,out.x) && get_float(in,out.y) && get_float(in,out.z);
}
inline bool get_member(std::istream& in, std::optional<Member>& out) {
    Member m{};
    if (!get_pos(in,m.position) || !get_float(in,m.yaw) || !get_float(in,m.hp)) return false;
    out = m;
    return true;
}
inline void put_float(std::ostream& out, float v) { put(out,std::bit_cast<std::uint32_t>(v)); }
inline void put_pos(std::ostream& out, glm::vec3 p) {
    put_float(out,p.x); put_float(out,p.y); put_float(out,p.z);
}
inline void put_member(std::ostream& out, const Member& m) {
    put_pos(out,m.position); put_float(out,m.yaw); put_float(out,m.hp);
}
inline bool validate_records(std::span<const Record> records) {
    if (records.size() > max_records) return false;
    std::set<std::uint64_t> ids;
    for (const auto& r : records)
        if (!valid(r) || !ids.insert(r.id).second) return false;
    return true;
}
}

// LE binary: 8-byte magic, u32 count, then u64 id + three f32 anchor
// coordinates + u8 presence bits (1 adult, 2 calf) + each present member's
// three f32 position coordinates, f32 yaw, f32 HP, adult first. No padding.
inline bool read(std::istream& in, std::vector<Record>& records) {
    try {
        std::array<char,magic.size()> signature{};
        std::uint32_t count=0;
        if (!in.read(signature.data(),signature.size()) ||
            std::string_view(signature.data(),signature.size()) != magic ||
            !detail::get(in,count) || count > max_records) return false;
        std::vector<Record> loaded;
        loaded.reserve(count);
        std::set<std::uint64_t> ids;
        for (std::uint32_t i=0; i<count; ++i) {
            Record r{};
            std::uint8_t flags=0;
            if (!detail::get(in,r.id) || !detail::get_pos(in,r.anchor) ||
                !detail::get(in,flags) || flags < 1 || flags > 3 ||
                ((flags&1) && !detail::get_member(in,r.adult)) ||
                ((flags&2) && !detail::get_member(in,r.calf)) ||
                !valid(r) || !ids.insert(r.id).second) return false;
            loaded.push_back(r);
        }
        // peek sets eofbit, which is expected, not a failed read; an IO badbit
        // or even one extra byte means the entire snapshot is rejected.
        if (in.peek() != std::char_traits<char>::eof() || !in.eof() || in.bad()) return false;
        records.swap(loaded);
        return true;
    } catch (...) {
        return false;
    }
}

namespace detail {
inline void write_validated(std::ostream& out, std::span<const Record> records) {
    out.write(magic.data(),magic.size());
    put(out,static_cast<std::uint32_t>(records.size()));
    for (const auto& r : records) {
        put(out,r.id);
        put_pos(out,r.anchor);
        put(out,std::uint8_t((r.adult ? 1 : 0) | (r.calf ? 2 : 0)));
        if (r.adult) put_member(out,*r.adult);
        if (r.calf) put_member(out,*r.calf);
    }
}
inline bool missing(std::filesystem::file_status status, const std::error_code& ec) noexcept {
    return status.type() == std::filesystem::file_type::not_found &&
           (!ec || ec == std::errc::no_such_file_or_directory);
}
inline bool regular_or_missing(const std::filesystem::path& path) noexcept {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path,ec);
    return missing(status,ec) || (!ec && std::filesystem::is_regular_file(status));
}
}
inline bool write(std::ostream& out, std::span<const Record> records) {
    try {
        if (!detail::validate_records(records)) return false;
        detail::write_validated(out,records);
        return bool(out);
    } catch (...) {
        return false;
    }
}

inline bool load(const std::filesystem::path& path, std::vector<Record>& records) {
    try {
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path,ec);
        if (detail::missing(status,ec)) {
            records.clear(); // old untouched world; no snapshot yet
            return true;
        }
        if (ec || !std::filesystem::is_regular_file(status)) return false;
        std::ifstream in(path,std::ios::binary);
        return in && read(in,records);
    } catch (...) {
        return false;
    }
}

inline bool save(const std::filesystem::path& path, std::span<const Record> records) {
    // Only the checkpoint owner may write this path; serialize in that owner.
    try {
        auto temp=path;
        temp+=".tmp";
        if (!detail::validate_records(records) || !detail::regular_or_missing(path) ||
            !detail::regular_or_missing(temp)) return false;
        return Atomic_File::replace(path,[&](std::ostream& out) { detail::write_validated(out,records); });
    } catch (...) {
        return false;
    }
}
} // namespace Cold_Family_Save
