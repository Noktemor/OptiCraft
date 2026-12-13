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

template <typename T>
class Region_Cache {
public:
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
                if (found->second.builder == std::this_thread::get_id() &&
                    found->second.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    throw std::logic_error("Recursive build of the same generation region");
                m_lru.splice(m_lru.begin(), m_lru, found->second.lru);
                future = found->second.future;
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
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                promise->set_value(value);
                const auto found = m_entries.find(key);
                // A completed build from before clear() cannot evict the
                // replacement generation's cached regions.
                if (found != m_entries.end() && found->second.ticket == ticket) {
                    ++m_ready_count;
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

    // Non-blocking readiness probe used by the chunk scheduler. A cold regional build
    // must never be started by a latency-sensitive chunk worker: the scheduler puts that
    // column behind a separate regional preparation task instead.
    bool is_ready(int64_t key) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto found = m_entries.find(key);
        return found != m_entries.end() &&
               found->second.future.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }

    // Return a retained ready value without starting or waiting for construction.
    // Retaining the future under the lock also makes eviction after this check safe.
    std::shared_ptr<const T> try_get(int64_t key) {
        std::shared_future<std::shared_ptr<const T>> future;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto found = m_entries.find(key);
            if (found == m_entries.end() ||
                found->second.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return {};
            m_lru.splice(m_lru.begin(), m_lru, found->second.lru);
            future = found->second.future;
        }
        return future.get();
    }

    // Emergency RAM reclamation. Keep unfinished builds and active reader leases.
    // A waiter retaining the future remains safe even if its cache entry is removed.
    // No new allocations; callers can repeat this after accepted work has drained.
    size_t release_unused_ready() {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t released = 0;
        for (auto cursor = m_lru.begin(); cursor != m_lru.end();) {
            const auto found = m_entries.find(*cursor);
            const auto& future = found->second.future;
            if (future.wait_for(std::chrono::seconds(0)) != std::future_status::ready ||
                future.get().use_count() != 1) {
                ++cursor;
                continue;
            }
            m_entries.erase(found);
            cursor = m_lru.erase(cursor);
            --m_ready_count;
            ++released;
        }
        return released;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lru.clear();
        m_entries.clear();
        m_ready_count = 0;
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
    };
    std::unordered_map<int64_t, Entry> m_entries;
    uint64_t m_next_ticket = 0;
    size_t m_ready_count = 0;

    // In-flight entries can temporarily exceed the LRU capacity by at most
    // the number of concurrent builders. Only completed entries are evictable.
    // Called under m_mutex, performs no allocations.
    void trim_ready_locked(size_t capacity) {
        auto cursor = m_lru.end();
        while (m_ready_count > capacity && cursor != m_lru.begin()) {
            --cursor;
            const auto found = m_entries.find(*cursor);
            if (found->second.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                continue;
            m_entries.erase(found);
            --m_ready_count;
            cursor = m_lru.erase(cursor);
        }
    }
};

#endif // OPTICRAFT_REGION_CACHE_H
