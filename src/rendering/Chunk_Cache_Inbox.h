#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// A world-owner notification channel, not a GPU resource owner. Revisions
// fence retained render snapshots against already consumed invalidations.
// No lock is held during graphics work. Overflow/allocation failure escalates
// to a conservative full cache reset instead of losing an eviction.
template<class Key>
class Chunk_Cache_Inbox final {
public:
    static constexpr std::size_t max_pending = 4096;
    struct Batch {
        std::uint64_t revision = 0;
        bool reset = false;
        std::vector<Key> unloaded;
    };

    void post(Key key) {
        std::lock_guard lock(m_mutex);
        ++m_revision;
        if (m_reset) return;
        if (m_unloaded.size() < max_pending) {
            try { m_unloaded.push_back(std::move(key)); return; }
            catch (...) { /* A full reset needs no allocation. */ }
        }
        m_reset = true;
        m_unloaded.clear();
    }

    void reset_world() {
        std::lock_guard lock(m_mutex);
        ++m_revision;
        m_reset = true;
        m_unloaded.clear();
    }

    [[nodiscard]] std::uint64_t revision() const {
        std::lock_guard lock(m_mutex);
        return m_revision;
    }

    // Called only on the graphics owner, at a frame boundary. Notifications
    // posted during GPU cleanup remain queued for the next frame.
    [[nodiscard]] Batch take() {
        std::lock_guard lock(m_mutex);
        return take_locked();
    }
    // Preserve the previous complete graphics revision while the world is
    // building its next snapshot. Never consume newer events for an older view.
    [[nodiscard]] std::optional<Batch> take_for(std::uint64_t snapshot_revision) {
        std::lock_guard lock(m_mutex);
        if (m_revision != snapshot_revision) return std::nullopt;
        return take_locked();
    }
private:
    Batch take_locked() {
        Batch result;
        result.revision = m_revision;
        result.reset = std::exchange(m_reset, false);
        result.unloaded.swap(m_unloaded);
        return result;
    }
    mutable std::mutex m_mutex;
    std::uint64_t m_revision = 0;
    bool m_reset = false;
    std::vector<Key> m_unloaded;
};
