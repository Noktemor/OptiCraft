#pragma once

#include <utility>
#include <algorithm>
#include <thread>
#if defined(__linux__)
#include <sched.h>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <sstream>
#include <vector>
#endif

#if defined(__linux__)
namespace linux_resource_limits {
// The visible cgroup2 mount may be a subtree. Resolve the process membership
// against mountinfo instead of assuming /sys/fs/cgroup is the process group.
inline std::string unescape_mount(std::string_view input) {
    std::string out;
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\\' && i + 3 < input.size() &&
            input[i+1] >= '0' && input[i+1] <= '7' &&
            input[i+2] >= '0' && input[i+2] <= '7' &&
            input[i+3] >= '0' && input[i+3] <= '7') {
            out += static_cast<char>((input[i+1]-'0')*64 + (input[i+2]-'0')*8 + input[i+3]-'0');
            i += 3;
        } else out += input[i];
    }
    return out;
}
inline bool safe_absolute_path(std::string_view path) noexcept {
    if (path.empty() || path.front() != '/' || path.find('\0') != std::string_view::npos) return false;
    while (!path.empty()) {
        path.remove_prefix(1);
        const auto end = path.find('/');
        const auto part = path.substr(0, end);
        if (part == "." || part == "..") return false;
        if (end == std::string_view::npos) break;
        path.remove_prefix(end);
    }
    return true;
}
inline bool is_within(std::string_view path, std::string_view root) noexcept {
    return root == "/" || path == root ||
        (path.size() > root.size() && path.starts_with(root) && path[root.size()] == '/');
}
inline std::vector<std::string> cgroup2_ancestors(
    const char* membership = "/proc/self/cgroup", const char* mounts = "/proc/self/mountinfo") {
    std::ifstream groups(membership);
    std::string line, group;
    while (std::getline(groups,line)) if (line.starts_with("0::")) { group = line.substr(3); break; }
    if (!safe_absolute_path(group)) return {};
    std::ifstream mountinfo(mounts);
    std::string best_root, best_mount;
    while (std::getline(mountinfo,line)) {
        const auto split = line.find(" - ");
        if (split == std::string::npos || !std::string_view(line).substr(split+3).starts_with("cgroup2 ")) continue;
        std::istringstream fields(line.substr(0,split));
        std::string id, parent, dev, root, mount;
        if (!(fields >> id >> parent >> dev >> root >> mount)) continue;
        root = unescape_mount(root); mount = unescape_mount(mount);
        if (!safe_absolute_path(root) || !safe_absolute_path(mount)) continue;
        if (!is_within(group,root)) continue;
        // Prefer the broadest visible hierarchy so ancestor limits aren't missed.
        if (best_root.empty() || root.size() < best_root.size()) {
            best_root = std::move(root); best_mount = std::move(mount);
        }
    }
    if (best_root.empty()) return {};
    auto suffix = group.substr(best_root == "/" ? 0 : best_root.size());
    std::string leaf = best_mount == "/" ? std::string{} : best_mount;
    if (suffix != "/") leaf += suffix;
    if (leaf.empty()) leaf = "/";
    if (!is_within(leaf,best_mount)) return {};
    std::vector<std::string> paths;
    for (;;) {
        paths.push_back(leaf);
        if (leaf == best_mount) break;
        const auto slash = leaf.rfind('/');
        if (slash == std::string::npos) return {};
        leaf.resize(slash == 0 ? 1 : slash);
        if (!is_within(leaf,best_mount)) return {};
    }
    return paths;
}
inline bool parse_number(std::string_view s, uint64_t& out) noexcept {
    if (s.empty()) return false;
    uint64_t value = 0;
    const auto parsed = std::from_chars(s.data(), s.data()+s.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != s.data()+s.size()) return false;
    out = value; return true;
}
inline bool read_number(const std::string& path, uint64_t& out) {
    std::ifstream f(path);
    std::string value;
    return (f >> value) && parse_number(value,out); // "max" = no finite limit
}
struct Memory_Sample {
    uint64_t total=0, available=0;
    bool valid() const noexcept { return total && available <= total; }
    void constrain(uint64_t limit, uint64_t used) noexcept {
        const auto headroom = used >= limit ? 0 : limit-used;
        // A zero cgroup limit is a real exhausted budget, not an invalid reading.
        const auto nonzero_limit = std::max<uint64_t>(1,limit);
        if (!valid()) { total=nonzero_limit; available=headroom; }
        else { total=std::min(total,nonzero_limit); available=std::min({available,headroom,total}); }
    }
};
inline Memory_Sample constrain_memory(Memory_Sample sample, const std::vector<std::string>& paths) {
    for (const auto& path : paths) {
        uint64_t used=0, limit=0;
        if (!read_number(path+"/memory.current",used)) continue;
        if (read_number(path+"/memory.max",limit)) sample.constrain(limit,used);
        if (read_number(path+"/memory.high",limit)) sample.constrain(limit,used);
    }
    return sample;
}
inline unsigned constrain_cpu(unsigned hw, const std::vector<std::string>& paths) {
    for (const auto& path : paths) {
        std::ifstream f(path+"/cpu.max");
        std::string quota, period;
        uint64_t q=0,p=0;
        if ((f >> quota >> period) && parse_number(quota,q) && parse_number(period,p) && p) {
            // Fractional quotas round up: one worker can use the remaining slice.
            const auto cpus = std::max<uint64_t>(1,q/p + (q%p != 0));
            hw = static_cast<unsigned>(std::min<uint64_t>(hw,cpus));
        }
    }
    return hw;
}
inline unsigned cpu_quota() noexcept {
    // Pool sizes are fixed for their lifetime. Avoid procfs reads in each tick.
    static const unsigned quota = []() noexcept {
        try { return constrain_cpu(~0u,cgroup2_ancestors()); }
        catch (...) { return ~0u; }
    }();
    return quota;
}
} // namespace linux_resource_limits
#endif

// Use the CPUs the process can actually run on, not the host-wide count.
inline unsigned available_cpu_threads() noexcept {
    unsigned hw = std::max(1u, std::thread::hardware_concurrency());
#if defined(__linux__)
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (sched_getaffinity(0, sizeof(mask), &mask) == 0) {
        const int count = CPU_COUNT(&mask);
        if (count > 0) hw = std::min(hw, static_cast<unsigned>(count));
    }
    hw = std::min(hw, linux_resource_limits::cpu_quota());
#endif
    return hw;
}

// Both render and tick parallel_for own a small pool. Reserve their capacity
// plus the frontend and simulation owner before admitting chunk workers.
constexpr unsigned frame_pool_workers(unsigned hw) noexcept {
    return hw >= 9 ? 2u : (hw >= 6 ? 1u : 0u);
}
constexpr unsigned chunk_pool_workers(unsigned hw) noexcept {
    const unsigned reserve = std::max(4u, 2u + 2u * frame_pool_workers(hw));
    return std::clamp(hw > reserve ? hw - reserve : 0u, 2u, 16u);
}

// A constructor that has already started a thread must stop and join it before
// unwinding. Destruction of a joinable std::thread otherwise calls terminate.
// Rollback must signal every started worker, then join; it must not throw.
template<class Start, class Rollback>
void start_threads_transactionally(Start&& start, Rollback&& rollback) {
    try {
        std::forward<Start>(start)();
    } catch (...) {
        std::forward<Rollback>(rollback)();
        throw;
    }
}
