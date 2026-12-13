#include "world/storage/Chunk_IO.h"

#include "utils/logging/Logger.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <map>
#include <utility>

namespace {
uint32_t tag_of(uint64_t head) { return static_cast<uint32_t>(head >> 32); }
} // namespace

Chunk_IO::Chunk_IO(size_t stage_count)
    : m_stage_count(stage_count),
      m_stages(new Chunk_Block_Grid[stage_count + kReadReserve]),
      m_headers(new Header[stage_count]) {
    // Свободный список: 0 -> 1 -> ... -> stage_count-1.
    for (size_t i = 0; i < stage_count; ++i) {
        m_headers[i].next.store(i + 1 < stage_count ? static_cast<uint32_t>(i + 1) : kNone,
                                std::memory_order_relaxed);
    }
    m_free_head.store(pack(0, stage_count > 0 ? 0 : kNone), std::memory_order_relaxed);
    m_read_free.reserve(kReadReserve);
    for (size_t i = 0; i < kReadReserve; ++i) m_read_free.push_back(static_cast<uint32_t>(stage_count + i));
    // Each admitted item owns one of stage_count write slots. No allocation is
    // needed to transfer or retain those items, including on a failed write.
    m_queue.reserve(stage_count);
    m_failed.reserve(stage_count);
    m_writer_batch.reserve(stage_count);
    m_writer_saved.resize(stage_count);
    m_writer = std::thread(&Chunk_IO::writer_loop, this);
}

Chunk_IO::~Chunk_IO() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_queue_cv.notify_all();
    if (m_writer.joinable()) m_writer.join();
    try { if (!m_failed.empty()) LOG_ERROR("Chunk_IO: shutdown with uncommitted snapshots: " + std::to_string(m_failed.size())); } catch (...) {}
}

uint32_t Chunk_IO::acquire_stage() {
    uint64_t head = m_free_head.load(std::memory_order_acquire);
    while (true) {
        const uint32_t index = static_cast<uint32_t>(head);
        if (index == kNone) return kNone;
        const uint32_t next = m_headers[index].next.load(std::memory_order_relaxed);
        if (m_free_head.compare_exchange_weak(head, pack(tag_of(head) + 1, next),
                                              std::memory_order_acquire, std::memory_order_acquire)) {
            return index;
        }
    }
}

uint32_t Chunk_IO::acquire_stage_wait() {
    std::unique_lock<std::mutex> lock(m_stage_wait_mutex);
    m_stage_available_cv.wait(lock, [this] { return !m_read_free.empty(); });
    const uint32_t index = m_read_free.back();
    m_read_free.pop_back();
    return index;
}

void Chunk_IO::release_stage(uint32_t index) {
    {
        // Меняем состояние под тем же mutex, под которым acquire_stage_wait проверяет predicate.
        std::lock_guard<std::mutex> lock(m_stage_wait_mutex);
        if (index >= m_stage_count) {
            m_read_free.push_back(index);
        } else {
            uint64_t head = m_free_head.load(std::memory_order_acquire);
            do {
                m_headers[index].next.store(static_cast<uint32_t>(head), std::memory_order_relaxed);
            } while (!m_free_head.compare_exchange_weak(head, pack(tag_of(head) + 1, index),
                                                        std::memory_order_release, std::memory_order_acquire));
        }
    }

    // Разбудить disk_reader, если он ждал свободный stage для чтения сохранённого чанка.
    m_stage_available_cv.notify_all();
}

bool Chunk_IO::enqueue_write(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                             const Chunk_Block_Grid& blocks) {
    return enqueue_write_impl(region, key, blocks, false);
}

bool Chunk_IO::enqueue_procedural_write(const std::shared_ptr<Region_File>& region,
                                        const Region_File::Key& key, const Chunk_Block_Grid& blocks) {
    return enqueue_write_impl(region, key, blocks, true);
}

bool Chunk_IO::enqueue_write_impl(const std::shared_ptr<Region_File>& region, const Region_File::Key& key,
                                  const Chunk_Block_Grid& blocks, bool procedural) {
    if (!region) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stop || (procedural && m_procedural_pauses != 0)) return false;
        const Pending_Key pending_key{region.get(), key};
        const auto pending = m_pending.find(pending_key);
        // A delayed generator must never replace a queued, in-flight or failed edit.
        // Unknown disk presence is resolved atomically by the region writer.
        if (procedural && (pending != m_pending.end() ||
            region->cached_presence(key) == Region_File::Presence::Present)) return false;
        if (pending != m_pending.end()) {
            const auto same = [&](const Write_Item& item) {
                return item.region.get() == region.get() && item.key == key && item.stage == pending->second.stage;
            };
            for (auto* list : {&m_queue, &m_failed}) {
                const auto it = std::find_if(list->begin(), list->end(), same);
                if (it != list->end()) {
                    try {
                        Chunk_Block_Grid snapshot(blocks);
                        m_stages[it->stage] = std::move(snapshot);
                    } catch (const std::bad_alloc&) { return false; }
                    it->procedural = procedural; // an edit promotes an optional queued snapshot
                    pending->second.procedural = procedural;
                    return true; // not in flight, safe to coalesce without another stage
                }
            }
        }
        const uint32_t index = acquire_stage();
        if (index == kNone) return false;
        try {
            // The stage is private until both queue and pending index agree.
            m_stages[index] = blocks;
            m_queue.push_back({region, key, index, procedural});
            try { m_pending.insert_or_assign(pending_key,Pending_Value{index, procedural}); }
            catch (...) { m_queue.pop_back(); throw; }
        } catch (const std::bad_alloc&) {
            release_stage(index);
            return false;
        }
    }
    m_queue_cv.notify_one();
    return true;
}

bool Chunk_IO::has_saved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_pending.count(Pending_Key{region.get(), key})) return true;
    }
    // Замок очереди уже отпущен: писатель держит замок региона, и вложенных захватов быть не должно.
    return region && region->cached_presence(key) != Region_File::Presence::Absent;
}

bool Chunk_IO::confirm_recovery_snapshot(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    if(!region) return false;
    {
        std::lock_guard lock(m_mutex);
        if(m_pending.count(Pending_Key{region.get(),key})) return false;
    }
    return region->recovery_snapshot_cached(key);
}

bool Chunk_IO::confirm_unsaved(const std::shared_ptr<Region_File>& region, const Region_File::Key& key) {
    if (!region) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_pending.count(Pending_Key{region.get(),key})) return false;
    }
    return region->cached_presence(key) == Region_File::Presence::Absent;
}

void Chunk_IO::read_batch(const std::shared_ptr<Region_File>& region,
                          const std::vector<Region_File::Key>& keys, std::vector<uint32_t>& stages) {
    if (keys.size() > kReadReserve) throw std::invalid_argument("Chunk_IO: read batch exceeds reserve");
    stages.assign(keys.size(), kNone);
    if (!region || keys.empty()) return;

    std::vector<size_t> disk_index;
    std::vector<Region_File::Key> read_keys;
    std::vector<Chunk_Block_Grid*> read_outs;
    disk_index.reserve(keys.size());
    read_keys.reserve(keys.size());
    read_outs.reserve(keys.size());

    // Сначала резервируем выходной stage для каждого ключа. Если чанк ещё находится
    // в очереди записи, копируем наиболее свежую версию прямо из её буфера. Если запись
    // уже завершилась, читаем этот же ключ с диска ниже, одним упорядоченным batch-вызовом.
    // Важное отличие от прежней логики: исчерпание пула теперь приводит к ожиданию, а не к
    // возврату kNone, который Chunk_Manager ошибочно трактовал как «чанка нет — генерировать».
    // Reserve the whole batch atomically. Two concurrent readers must not each
    // hold a partial batch while waiting for the other one's read slots.
    {
        std::unique_lock lock(m_stage_wait_mutex);
        m_stage_available_cv.wait(lock, [&] { return m_read_free.size() >= keys.size(); });
        for (auto& index : stages) {
            index = m_read_free.back();
            m_read_free.pop_back();
        }
    }
    try {
        for (size_t i = 0; i < keys.size(); ++i) {
            const uint32_t output_stage = stages[i];

            bool copied_from_pending = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                const auto it = m_pending.find(Pending_Key{region.get(), keys[i]});
                if (it != m_pending.end() && !it->second.procedural) {
                    // Пока удерживается m_mutex, писатель не может удалить запись из pending
                    // и освободить её stage; поэтому источник остаётся валидным на всё копирование.
                    m_stages[output_stage] = m_stages[it->second.stage];
                    copied_from_pending = true;
                }
            }

            if (!copied_from_pending) {
                disk_index.push_back(i);
                read_keys.push_back(keys[i]);
                read_outs.push_back(&m_stages[output_stage]);
            }
        }

        if (read_keys.empty()) return;

        // Region_File сам сортирует ключи по секторам на диске, уменьшая количество seek.
        std::vector<uint8_t> ok;
        region->read_batch(read_keys, read_outs, ok);
        // A procedural stage is only a cache candidate, not proof of absence
        // on disk. In particular a cold index or a concurrent GPU write may
        // cause the insert-only writer to skip it. Never expose it as saved data.
        // Recheck authoritative CPU writes admitted while disk I/O was running.
        // An overlapping write that has already completed may be linearized
        // after the disk read; the caller still owns key publication ordering.
        {
            std::lock_guard lock(m_mutex);
            for (size_t j = 0; j < disk_index.size(); ++j) {
                const auto i = disk_index[j];
                const auto it = m_pending.find(Pending_Key{region.get(), keys[i]});
                if (it != m_pending.end() && !it->second.procedural) {
                    m_stages[stages[i]] = m_stages[it->second.stage];
                    ok[j] = 1;
                }
            }
        }
        for (size_t j = 0; j < disk_index.size(); ++j) {
            if (!ok[j]) {
                // kNone means read failed OR absent. Caller must confirm absence before generation.
                release_stage(stages[disk_index[j]]);
                stages[disk_index[j]] = kNone;
            }
        }
    } catch (...) {
        for (auto& index : stages) {
            if (index != kNone) release_stage(index);
            index = kNone;
        }
        throw;
    }
}

bool Chunk_IO::drain() {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_idle_cv.wait(lock, [this] { return m_queue.empty() && !m_busy && !m_retry_failed; });
    if (!m_failed.empty()) {
        m_retry_failed = true;
        m_queue_cv.notify_one();
        m_idle_cv.wait(lock, [this] { return m_queue.empty() && !m_busy && !m_retry_failed; });
    }
    return m_failed.empty();
}

void Chunk_IO::writer_loop() {
    while (true) {
        auto& batch = m_writer_batch;
        auto& saved = m_writer_saved;
        batch.clear();
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            const auto ready = [this] { return m_stop || m_retry_failed || !m_queue.empty(); };
            if (m_failed.empty()) m_queue_cv.wait(lock, ready);
            else m_queue_cv.wait_for(lock, std::chrono::seconds(1), ready);
            if (m_stop && m_queue.empty() && m_failed.empty()) return;
            // Retry only on timeout, explicit drain, or shutdown. A busy producer must not
            // cause a tight loop of failing disk operations.
            if (m_retry_failed || m_stop || m_queue.empty()) {
                batch.swap(m_failed);
                m_retry_failed = false;
            }
            for (auto& item : m_queue) batch.push_back(std::move(item));
            m_queue.clear();
            m_busy = true;
        }
        std::fill_n(saved.begin(), batch.size(), uint8_t{0});
        try {
            std::map<std::pair<const Region_File*, bool>, std::vector<size_t>> groups;
            for (size_t i = 0; i < batch.size(); ++i)
                groups[{batch[i].region.get(), batch[i].procedural}].push_back(i);
            for (const auto& [group, indices] : groups) {
                const bool procedural = group.second;
                std::vector<Region_File::Key> keys;
                std::vector<const Chunk_Block_Grid*> blocks;
                for (size_t i : indices) {
                    keys.push_back(batch[i].key);
                    blocks.push_back(&m_stages[batch[i].stage]);
                }
                const auto& region = batch[indices.front()].region;
                bool ok = false;
                for (int attempt = 0; attempt < 3 && !ok; ++attempt)
                    ok = procedural ? region->write_procedural_batch(keys, blocks) : region->write_batch(keys, blocks);
                if (ok) for (size_t i : indices) saved[i] = 1;
                else {
                    for (size_t j = 0; j < indices.size(); ++j) {
                        bool one = false;
                        if (procedural) {
                            // Use the same insert-only contract in the fallback route.
                            const std::vector<Region_File::Key> one_key{keys[j]};
                            const std::vector<const Chunk_Block_Grid*> one_block{blocks[j]};
                            for (int attempt = 0; attempt < 3 && !one; ++attempt)
                                one = region->write_procedural_batch(one_key, one_block);
                        } else {
                            for (int attempt = 0; attempt < 3 && !one; ++attempt) one = region->write(keys[j], *blocks[j]);
                        }
                        saved[indices[j]] = one;
                    }
                }
            }
        } catch (...) {
            // Any unconfirmed item remains pending; confirmed groups keep their
            // success bits. The next retry can run even after allocation failure.
        }
        bool stopping = false;
        size_t failed_count = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (size_t i = 0; i < batch.size(); ++i) {
                auto& item = batch[i];
                const auto it = m_pending.find(Pending_Key{item.region.get(), item.key});
                const bool latest = it != m_pending.end() && it->second.stage == item.stage;
                if (!saved[i] && latest) {
                    m_failed.push_back(std::move(item)); // retain latest snapshot until acknowledged
                    continue;
                }
                if (latest) m_pending.erase(it);
                release_stage(item.stage);
            }
            failed_count = m_failed.size();
            m_busy = false;
            stopping = m_stop && m_queue.empty();
        }
        m_idle_cv.notify_all();
        try { if (failed_count) LOG_ERROR("Chunk_IO: retained uncommitted snapshots: " + std::to_string(failed_count)); } catch (...) {}
        if (stopping) return; // never hang the process on permanent storage failure
    }
}
