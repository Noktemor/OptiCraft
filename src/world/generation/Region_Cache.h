#ifndef OPTICRAFT_REGION_CACHE_H
#define OPTICRAFT_REGION_CACHE_H

// LRU-кэш регионов для генераторов (пещеры, реки), который НЕ держит замок во время построения.
//
// Раньше регион строился под общим мьютексом: один поток считал регион ~0.4 с, а все остальные
// потоки, которым нужен любой другой регион, ждали. Здесь:
//  * первый запросивший ключ создаёт пустое «будущее» и строит регион без замка;
//  * остальные запросившие ТОТ ЖЕ ключ ждут это будущее;
//  * запросы разных регионов строятся параллельно.
// Результат от порядка построения не зависит: регионы детерминированы по мировым координатам.

#include <cstddef>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <thread>
#include <stdexcept>

template <typename T, bool TrackGlobal = false>
class Region_Cache {
public:
    struct Usage { size_t ready=0, pending=0, payload_bytes=0; };
    // Snapshot is O(1); contention is explicitly unknown, not zero.
    std::optional<Usage> try_usage() const {
        std::unique_lock lock(m_mutex,std::try_to_lock);
        if(!lock)return std::nullopt;
        return Usage{m_ready_count,m_entries.size()-m_ready_count,m_ready_bytes};
    }
    // Rolling sums for nested caches whose parent may no longer be resident.
    static Usage global_usage() noexcept requires TrackGlobal {
        return {s_global_ready.load(std::memory_order_relaxed),0,s_global_bytes.load(std::memory_order_relaxed)};
    }
    ~Region_Cache(){if constexpr(TrackGlobal)clear();}

    // build() вызывается без замка и возвращает std::unique_ptr<T> (или исключение).
    template <typename Build>
    std::shared_ptr<const T> get(int64_t key, size_t capacity, Build&& build) {
        std::optional<std::promise<std::shared_ptr<const T>>> promise;
        Future future;
        uint64_t ticket = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto found = m_entries.find(key);
            if (found != m_entries.end()) {
                auto& entry=found->second;
                if (entry.ready) {
                    m_lru.splice(m_lru.begin(), m_lru, entry.lru);
                    return entry.ready;
                }
                if (entry.builder == std::this_thread::get_id())
                    throw std::logic_error("Recursive build of the same generation region");
                m_lru.splice(m_lru.begin(), m_lru, entry.lru);
                future = entry.future;
            } else {
                promise.emplace();
                future = promise->get_future().share();
                ticket = ++m_next_ticket;
                m_lru.push_front(key);
                try {
                    m_entries.emplace(key, Entry{future, m_lru.begin(), ticket, std::this_thread::get_id()});
                } catch (...) {
                    m_lru.pop_front(); // index publication failed; no orphan LRU node
                    throw;
                }
                // Never evict an unfinished build: another request for the
                // same key would start a duplicate expensive region build.
                trim_ready_locked(capacity);
            }
        }

        if (!promise) return future.get();

        try {
            std::shared_ptr<const T> value = build();
            if (!value) throw std::runtime_error("Region builder returned no data");
            const size_t bytes=payload_size(*value);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                promise->set_value(value);
                const auto found = m_entries.find(key);
                // A completed build from before clear() cannot evict the
                // replacement generation's cached regions.
                if (found != m_entries.end() && found->second.ticket == ticket) {
                    // A completed entry needs a retained immutable value,
                    // not a shared-state future. Waiters who copied the
                    // pending future still own its state and result.
                    found->second.ready=value;
                    found->second.future=Future{};
                    found->second.builder={};
                    found->second.payload_bytes=bytes;
                    ++m_ready_count;
                    m_ready_bytes+=bytes;
                    if constexpr(TrackGlobal){
                        s_global_ready.fetch_add(1,std::memory_order_relaxed);
                        s_global_bytes.fetch_add(bytes,std::memory_order_relaxed);
                    }
                    trim_ready_locked(capacity);
                }
            }
            return value;
        } catch (...) {
            const auto failure = std::current_exception();
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                const auto found = m_entries.find(key);
                // An evicted/cleared build must not erase a newer attempt at this key.
                if (found != m_entries.end() && found->second.ticket == ticket) {
                    m_lru.erase(found->second.lru);
                    m_entries.erase(found);
                }
            }
            promise->set_exception(failure); // existing waiters see the original failure
            std::rethrow_exception(failure);
        }
    }

    enum class Probe : uint8_t { Missing, Pending, Ready, Unknown };
    // Forecast-only observation. Never waits on the cache lock or future,
    // starts a builder, touches LRU or allocates. Unknown means skip optional
    // work, not proof that terrain exists.
    Probe probe(int64_t key)const{
        std::unique_lock lock(m_mutex,std::try_to_lock);if(!lock)return Probe::Unknown;
        const auto found=m_entries.find(key);if(found==m_entries.end())return Probe::Missing;
        return found->second.ready?Probe::Ready:Probe::Pending;
    }

    // Non-blocking readiness probe used by the chunk scheduler. A cold regional build
    // must never be started by a latency-sensitive chunk worker: the scheduler puts that
    // column behind a separate regional preparation task instead.
    bool is_ready(int64_t key) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto found = m_entries.find(key);
        return found != m_entries.end() && bool(found->second.ready);
    }

    // Return a retained ready value without starting or waiting for construction.
    // Copying the immutable value under the lock makes later eviction safe.
    std::shared_ptr<const T> try_get(int64_t key) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto found = m_entries.find(key);
        if(found==m_entries.end()||!found->second.ready)return {};
        m_lru.splice(m_lru.begin(), m_lru, found->second.lru);
        return found->second.ready;
    }

    // Non-blocking immutable lease for advisory proof reuse. No LRU mutation.
    std::shared_ptr<const T> peek_ready(int64_t key) const {
        std::unique_lock lock(m_mutex,std::try_to_lock);
        if(!lock)return {};
        const auto found=m_entries.find(key);
        return found==m_entries.end()?std::shared_ptr<const T>{}:found->second.ready;
    }

    // Emergency RAM reclamation. Keep unfinished builds and active reader leases.
    // A waiter retaining the future remains safe even if its cache entry is removed.
    // No new allocations; callers can repeat this after accepted work has drained.
    size_t release_unused_ready() {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t released = 0;
        for (auto cursor = m_lru.begin(); cursor != m_lru.end();) {
            const auto found = m_entries.find(*cursor);
            const auto& ready = found->second.ready;
            if (!ready || ready.use_count() != 1) {
                ++cursor;
                continue;
            }
            forget_ready_locked(found->second);
            m_entries.erase(found);
            cursor = m_lru.erase(cursor);
            ++released;
        }
        return released;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if constexpr(TrackGlobal){
            s_global_ready.fetch_sub(m_ready_count,std::memory_order_relaxed);
            s_global_bytes.fetch_sub(m_ready_bytes,std::memory_order_relaxed);
        }
        m_lru.clear();
        m_entries.clear();
        m_ready_count = m_ready_bytes = 0;
    }

private:
    using Future = std::shared_future<std::shared_ptr<const T>>;

    mutable std::mutex m_mutex;
    std::list<int64_t> m_lru;   // самый свежий ключ — в начале
    struct Entry {
        Future future;
        std::list<int64_t>::iterator lru;
        uint64_t ticket;
        std::thread::id builder;
        size_t payload_bytes=0;
        std::shared_ptr<const T> ready;
    };
    std::unordered_map<int64_t, Entry> m_entries;
    uint64_t m_next_ticket = 0;
    size_t m_ready_count = 0, m_ready_bytes=0;
    inline static std::atomic<size_t> s_global_ready{0},s_global_bytes{0};

    static size_t payload_size(const T& value) noexcept {
        if constexpr(requires{value.cache_payload_bytes();})return value.cache_payload_bytes();
        else return sizeof(T);
    }
    void forget_ready_locked(const Entry& e) noexcept {
        --m_ready_count;
        m_ready_bytes-=e.payload_bytes;
        if constexpr(TrackGlobal){
            s_global_ready.fetch_sub(1,std::memory_order_relaxed);
            s_global_bytes.fetch_sub(e.payload_bytes,std::memory_order_relaxed);
        }
    }

    // In-flight entries can temporarily exceed the LRU capacity by at most
    // the number of concurrent builders. Only completed entries are evictable.
    // Called under m_mutex, performs no allocations.
    void trim_ready_locked(size_t capacity) {
        auto cursor = m_lru.end();
        while (m_ready_count > capacity && cursor != m_lru.begin()) {
            --cursor;
            const auto found = m_entries.find(*cursor);
            if (!found->second.ready)continue;
            forget_ready_locked(found->second);
            m_entries.erase(found);
            cursor = m_lru.erase(cursor);
        }
    }
};

#endif // OPTICRAFT_REGION_CACHE_H
