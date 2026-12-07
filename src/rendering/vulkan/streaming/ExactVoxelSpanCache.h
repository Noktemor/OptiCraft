#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

namespace OptiCraft::Vulkan {

// Exact CPU-owned voxel delta cache. Decides which bytes to upload; never
// generates geometry or approximates block, metadata or light values.
// Only block/meta channels are cacheable: resident lighting may write light
// on the GPU independently of CPU packet traffic.
// The cache is an optimization. An eviction, page relocation, slot reuse or
// external GPU source ALWAYS falls back to a complete authoritative upload.
class ExactVoxelSpanCache final {
public:
    static constexpr std::size_t kSpanWords = 64; // 256-byte pages; uint32_t-aligned Vulkan copies
    static constexpr std::size_t kBridgePages = 1; // overfetch at most one unchanged page
    static constexpr std::size_t kMaxRegions = 96;
    static constexpr std::size_t kDefaultBudgetBytes = 24u * 1024u * 1024u;

    struct Span {
        std::uint32_t firstWord = 0;
        std::uint32_t wordCount = 0;
    };
    enum class Mode { Full, Reuse, Patches };
    struct Plan {
        Mode mode = Mode::Full;
        std::vector<Span> spans;
        std::size_t copiedBytes = 0;
    };

    void reset(std::size_t slots, std::size_t budgetBytes = kDefaultBudgetBytes) {
        entries_.clear();
        entries_.resize(slots * 2u);
        usedBytes_ = 0;
        tick_ = 0;
        budgetBytes_ = budgetBytes;
    }
    void clear() noexcept {
        entries_.clear();
        usedBytes_ = 0;
        tick_ = 0;
    }
    void invalidate(std::uint32_t slot, std::size_t kind) noexcept {
        if (kind >= 2 || std::size_t(slot) * 2u + kind >= entries_.size()) return;
        auto& entry = entries_[std::size_t(slot) * 2u + kind];
        usedBytes_ -= entry.words.size() * sizeof(std::uint32_t);
        entry.words.clear();
        entry.pageWord = 0;
        entry.valid = false;
        entry.lastUsed = 0;
    }
    void invalidateSlot(std::uint32_t slot) noexcept {
        invalidate(slot, 0);
        invalidate(slot, 1);
    }
    std::size_t usedBytes() const noexcept {return usedBytes_;}

    Plan plan(std::uint32_t slot, std::size_t kind, std::uint64_t pageWord,
              std::span<const std::uint32_t> authoritative) {
        Plan result;
        result.copiedBytes = authoritative.size_bytes();
        if (kind >= 2 || std::size_t(slot) * 2u + kind >= entries_.size() ||
            authoritative.empty() || authoritative.size_bytes() > budgetBytes_) {
            invalidate(slot, kind);
            return result;
        }
        auto& entry = entries_[std::size_t(slot) * 2u + kind];
        const bool comparable = entry.valid && entry.pageWord == pageWord &&
            entry.words.size() == authoritative.size();
        if (comparable) {
            const auto size = authoritative.size();
            const auto pages = (size + kSpanWords - 1) / kSpanWords;
            std::size_t begin = 0, end = 0, dirtyPages = 0;
            bool pending = false;
            for (std::size_t page = 0; page < pages; ++page) {
                const auto first = page * kSpanWords;
                const auto count = std::min(kSpanWords, size - first);
                const bool dirty = std::memcmp(entry.words.data() + first,
                    authoritative.data() + first, count * sizeof(std::uint32_t)) != 0;
                if (!dirty) continue;
                ++dirtyPages;
                if (!pending) {begin = page; end = page + 1; pending = true;}
                else if (page <= end + kBridgePages) end = page + 1;
                else {
                    appendSpan(result.spans, begin * kSpanWords,
                               std::min(end * kSpanWords, size));
                    begin = page; end = page + 1;
                }
            }
            if (pending) appendSpan(result.spans, begin * kSpanWords,
                                    std::min(end * kSpanWords, size));
            std::size_t patchWords = 0;
            for (const auto& region : result.spans) patchWords += region.wordCount;
            if (dirtyPages == 0) {
                result.mode = Mode::Reuse;
                result.spans.clear();
                result.copiedBytes = 0;
            } else if (result.spans.size() <= kMaxRegions && patchWords * 5u <= size * 3u) {
                result.mode = Mode::Patches;
                result.copiedBytes = patchWords * sizeof(std::uint32_t);
            } else {
                result.spans.clear(); // Full upload beats overfragmented patching
            }
        }
        // The shadow represents the authoritative contents AFTER the command
        // buffer containing this plan has executed. Queue order provides the
        // dependency against older frames; a cached shadow is never a GPU readback.
        const std::size_t oldBytes = entry.words.size() * sizeof(std::uint32_t);
        const std::size_t newBytes = authoritative.size_bytes();
        while (usedBytes_ - oldBytes + newBytes > budgetBytes_) {
            auto oldest = entries_.end();
            for (auto it = entries_.begin(); it != entries_.end(); ++it)
                if (&*it != &entry && !it->words.empty() &&
                    (oldest == entries_.end() || it->lastUsed < oldest->lastUsed)) oldest = it;
            if (oldest == entries_.end()) break;
            usedBytes_ -= oldest->words.size() * sizeof(std::uint32_t);
            oldest->words.clear(); oldest->valid = false;
        }
        entry.words.assign(authoritative.begin(), authoritative.end());
        usedBytes_ = usedBytes_ - oldBytes + newBytes;
        entry.pageWord = pageWord;
        entry.valid = true;
        entry.lastUsed = ++tick_;
        return result;
    }
private:
    struct Entry {
        std::vector<std::uint32_t> words;
        std::uint64_t pageWord = 0, lastUsed = 0;
        bool valid = false;
    };
    static void appendSpan(std::vector<Span>& dst, std::size_t first, std::size_t end) {
        dst.push_back({static_cast<std::uint32_t>(first),
                       static_cast<std::uint32_t>(end - first)});
    }
    std::vector<Entry> entries_;
    std::size_t usedBytes_ = 0, budgetBytes_ = kDefaultBudgetBytes;
    std::uint64_t tick_ = 0;
};

} // namespace OptiCraft::Vulkan
