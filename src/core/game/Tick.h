//
// Created by noktemor on 14.10.2026.
//

#ifndef OPTICRAFT_TICK_H
#define OPTICRAFT_TICK_H

//
// Tick.h — централизованные игровые тики (фиксированный шаг, 20 в секунду).
//
//  * Tick_Clock       — аккумулятор: превращает переменный dt кадра в целое число тиков.
//  * Tick_Scheduler   — реестр систем. Каждая система регистрируется с фазой (Pre / Simulate /
//                       Post) и порядком внутри фазы. Порядок не зависит от FPS.
//  * Tick_Event_Bus   — типизированные события. emit() ставит событие в очередь, доставка
//                       происходит в конце тика (flush), поэтому обработчик не меняет мир
//                       посреди работы другой системы.
//
// Системы получают фиксированный dt = Tick::SECONDS и ничего не знают о FPS.
// Сбор ввода, визуальная камера и рендер работают по кадрам; применение ввода идёт в тике.
//

#include <cstdint>
#include <functional>
#include <string>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>
#include <map>
#include <deque>
#include <cmath>
#include <algorithm>
#include <cstddef>
#include <chrono>
#include <stdexcept>
#include <limits>
#include <memory>
#include <variant>

namespace Tick {
    constexpr double STEP = 1.0 / 20.0;
    constexpr float SECONDS = static_cast<float>(STEP);  // длительность одного тика: 20 TPS
    constexpr int MAX_BACKLOG = 20;          // one second of simulation debt, bounded
    constexpr int MAX_PER_FRAME = 4;         // предел тиков за кадр (защита от спирали смерти)
}

// Independent jobs only: no shared world mutations; join before commit.
namespace Tick {
    void parallel_for(std::size_t count, std::size_t grain,
                      const std::function<void(std::size_t)>& fn);
    inline unsigned cooldown_ticks(double seconds) {
        return static_cast<unsigned>(std::ceil(std::max(0.0, seconds) / STEP - 1e-5));
    }
}

// --- События ----------------------------------------------------------------------------
// Типизированная шина: подписка и эмиссия работают с конкретным типом события, а внутри
// хранение стирается. Ошибка в типе данных ловится компилятором.
class Tick_Event_Bus {
public:
    Tick_Event_Bus() = default;
    // Queued closures capture this; moving/copying would target the old bus.
    Tick_Event_Bus(const Tick_Event_Bus&) = delete;
    Tick_Event_Bus& operator=(const Tick_Event_Bus&) = delete;
    Tick_Event_Bus(Tick_Event_Bus&&) = delete;
    Tick_Event_Bus& operator=(Tick_Event_Bus&&) = delete;
    template <typename E>
    void subscribe(std::function<void(const E&)> handler) {
        // Register handlers only outside delivery: growing the active vector
        // can invalidate the executing std::function and its iterators.
        if (m_flushing) throw std::logic_error("Cannot subscribe during event delivery");
        if (!handler) throw std::invalid_argument("Missing tick event handler");
        m_handlers[std::type_index(typeid(E))].push_back(
            [handler](const void* p) { handler(*static_cast<const E*>(p)); });
    }

    // Single writer. Ready batches are represented by a deadline marker, not
    // by copying every due event into the FIFO at the start of a tick.
    static constexpr unsigned delivery_limit = 4096;
    static constexpr auto time_limit = std::chrono::milliseconds(2);
    struct Stats {
        std::size_t high_water = 0;
        std::uint64_t delivered = 0;
        std::uint64_t budget_hits = 0;
        std::uint64_t continuation_slices = 0;
    };

    template <typename E>
    void emit(E event) {
        m_queue.emplace_back(Delivery([this, e = std::move(event)]() mutable { dispatch(e); }));
        ++m_immediate;
        note_pending();
    }

    // Contiguous source events occupy one ready entry and are still counted
    // and delivered individually. A handler may clear or append to the bus.
    template <typename Value, typename Make_Event>
    void emit_batch(std::vector<Value> values, Make_Event make_event) {
        if (values.empty()) return;
        if (values.size() == 1) { emit(make_event(values.front())); return; }
        const auto count = values.size();
        auto batch = std::make_shared<Batch>(Batch{
            [this, values=std::move(values), make_event=std::move(make_event)](std::size_t index) {
                decltype(auto) event=make_event(values[index]);
                dispatch(event);
            }, 0, count
        });
        m_queue.emplace_back(std::move(batch));
        m_immediate += count;
        note_pending();
    }
    template <typename Event>
    void emit_batch(std::vector<Event> events) {
        emit_batch(std::move(events), [](const Event& e) -> const Event& { return e; });
    }

    bool has_ready() const noexcept { return !m_queue.empty(); }

    void flush() {
        using Clock = std::chrono::steady_clock;
        // Callbacks can emit freely, but only the outer dispatcher may deliver.
        // Otherwise a later event reaches handlers before the current one finishes,
        // and recursive flushes can grow the stack and reset time accounting.
        if (m_flushing || !m_remaining || m_time_left <= Clock::duration::zero() || m_queue.empty()) return;
        m_flushing = true;
        struct Flush_Guard { bool& active; ~Flush_Guard() { active = false; } } guard{m_flushing};
        auto started = Clock::now();
        while (m_remaining && m_time_left > Clock::duration::zero() && !m_queue.empty()) {
            Delivery deliver;
            std::shared_ptr<Batch> batch;
            std::size_t batch_index = 0;
            if (auto* one = std::get_if<Delivery>(&m_queue.front())) {
                deliver = std::move(*one);
                m_queue.pop_front();
                --m_immediate;
            } else if (const auto* group = std::get_if<std::shared_ptr<Batch>>(&m_queue.front())) {
                batch = *group; // survives a reentrant clear()
                batch_index = batch->cursor++;
                --m_immediate;
                if (batch->cursor == batch->size) m_queue.pop_front();
            } else {
                auto it = m_delayed.begin();
                const auto cutoff = std::get<Deadline>(m_queue.front()).through;
                if (it == m_delayed.end() || it->first > cutoff) {
                    m_queue.pop_front();
                    continue;
                }
                deliver = std::move(it->second);
                m_delayed.erase(it);
                if (m_delayed.empty() || m_delayed.begin()->first > cutoff) m_queue.pop_front();
            }
            --m_remaining;
            ++m_stats.delivered;
            if (batch) batch->deliver(batch_index);
            else deliver();
            const auto now = Clock::now();
            m_time_left -= now - started;
            started = now;
        }
        if (!m_queue.empty() && (!m_remaining || m_time_left <= Clock::duration::zero()))
            ++m_stats.budget_hits;
    }

    template <typename E> void emit_after(std::uint64_t ticks, E event) {
        const auto delay = std::max<std::uint64_t>(1, ticks);
        if (delay > std::numeric_limits<std::uint64_t>::max() - m_tick)
            throw std::overflow_error("Tick event deadline overflow");
        m_delayed.emplace(m_tick + delay, [this, e = std::move(event)]() { dispatch(e); });
        note_pending();
    }
    // Scheduler supplies monotonically increasing tick IDs for the life of the bus.
    void begin_tick(std::uint64_t tick) {
        if (m_flushing) throw std::logic_error("Cannot begin a tick during event delivery");
        m_tick = tick;
        m_remaining = delivery_limit;
        m_time_left = time_limit;
        // Existing due batches keep their place relative to ordinary events.
        // Only newly eligible deadlines need a marker. O(log N), no mass promotion.
        const auto next = m_delayed.upper_bound(m_promoted_through);
        if (next != m_delayed.end() && next->first <= tick)
            m_queue.emplace_back(Deadline{tick});
        m_promoted_through = tick;
    }
    void clear() {
        m_queue.clear(); m_delayed.clear(); m_immediate = 0;
        m_remaining = 0; m_time_left = {}; m_promoted_through = m_tick; m_stats = {};
    }
    std::size_t pending() const { return m_immediate + m_delayed.size(); }
    const Stats& stats() const { return m_stats; }
    // Physical FIFO entries (a due-batch marker is one entry).
    std::size_t ready_storage_count() const { return m_queue.size(); }

private:
    friend class Tick_Scheduler;
    // Does not promote future deadlines or advance the bus clock.
    void renew_delivery_budget() noexcept {
        ++m_stats.continuation_slices;
        m_remaining=delivery_limit;
        m_time_left=time_limit;
    }
    void note_pending() { m_stats.high_water = std::max(m_stats.high_water, pending()); }
    template <typename E>
    void dispatch(const E& event) {
        auto it = m_handlers.find(std::type_index(typeid(E)));
        if (it == m_handlers.end()) return;
        for (auto& handler : it->second) handler(&event);
    }

    std::unordered_map<std::type_index, std::vector<std::function<void(const void*)>>> m_handlers;
    using Delivery = std::function<void()>;
    struct Deadline { std::uint64_t through; };
    struct Batch {
        std::function<void(std::size_t)> deliver;
        std::size_t cursor, size;
    };
    std::deque<std::variant<Delivery, Deadline, std::shared_ptr<Batch>>> m_queue;
    std::size_t m_immediate = 0;
    bool m_flushing = false;
    unsigned m_remaining = delivery_limit;
    std::chrono::steady_clock::duration m_time_left = time_limit;
    std::uint64_t m_promoted_through = 0;
    Stats m_stats;
    std::multimap<std::uint64_t, std::function<void()>> m_delayed;
    std::uint64_t m_tick = 0;
};

// --- Часы тиков -------------------------------------------------------------------------
class Tick_Clock {
public:
    // Возвращает, сколько тиков выполнить в этом кадре (0..MAX_PER_FRAME).
    int advance(double frame_dt, double speed = 1.0);
    void return_unexecuted(int ticks);
    unsigned backlog_ticks() const;
    std::uint64_t dropped_ticks() const { return m_dropped_ticks; }
    // Доля незавершённого тика [0, 1]; при долге отображаем последнюю физическую позу.
    float alpha() const;
    void reset();

private:
    double m_accumulator = 0.0;
    std::uint64_t m_dropped_ticks = 0;
};

// --- Планировщик ------------------------------------------------------------------------
enum class Tick_Phase {
    Input = -2,
    Physics = -1,
    Pre = 0,       // время, голод, таймеры
    Simulate = 1,  // мир, мобы, жидкости, культуры, предметы
    Post = 2       // уборка: удаление умерших существ и т.п.
};

class Tick_Scheduler {
public:
    using System_Fn = std::function<void(float dt)>;

    // Регистрация системы. Выполнение: сначала по фазе, затем по order (меньше — раньше).
    void add(const std::string& name, Tick_Phase phase, int order, System_Fn fn);

    // Вызывается каждый кадр, когда мир симулируется. Выполняет накопленные тики.
    // Возвращает число выполненных тиков.
    int run_frame(double frame_dt);
    void pause() { m_clock.reset(); }
    bool in_tick() const { return m_running; }
    bool has_ready_events() const noexcept { return m_events.has_ready(); }
    bool has_carried_events() const noexcept { return m_carry_ready && m_events.has_ready(); }
    // One bounded delivery-only slice on the current owner. No physics,
    // gameplay systems, or future deadlines run here.
    bool service_ready_events();
    void defer_frame_for_event_delivery(double frame_dt);
    // Finish the current tick (including its events), then yield to the frame owner.
    void request_frame_stop() noexcept { if(m_running)m_stop_after_tick=true; }
    std::uint64_t current_tick() const { return m_total_ticks + (m_running && !m_resuming_events ? 1 : 0); }
    void set_speed(float speed) { if (std::isfinite(speed)) m_speed = std::clamp(speed, 0.0f, 100.0f); }
    float speed() const { return m_speed; }

    // Сброс аккумулятора и очереди событий (например, при смене мира).
    void reset();

    Tick_Event_Bus& events() { return m_events; }
    float alpha() const { return m_clock.alpha(); }
    std::uint64_t total_ticks() const { return m_total_ticks; }
    std::uint64_t dropped_ticks() const { return m_clock.dropped_ticks(); }
    unsigned backlog_ticks() const { return m_clock.backlog_ticks(); }
    std::size_t system_count() const { return m_systems.size(); }
    struct Timing {
        std::string name;
        std::uint64_t calls = 0;
        double total_ms = 0, max_ms = 0;
    };
    void enable_timing(bool enabled) { m_timing_enabled = enabled; }
    // Периодический снимок, сортировка по худшей задержке; счётчики обнуляются.
    std::vector<Timing> take_timings();

private:
    struct Entry {
        std::string name;
        Tick_Phase phase;
        int order;
        System_Fn fn;
        Timing timing;
    };

    void sort_if_needed();
    void run_one_tick();
    void flush_events();
    static void record_time(Timing& timing, std::chrono::steady_clock::time_point start);

    Tick_Clock m_clock;
    float m_speed = 1.0f;
    std::vector<Entry> m_systems;
    bool m_dirty = false;
    bool m_timing_enabled = false;
    Timing m_event_timing{"event_dispatch"};
    Timing m_tick_timing{"whole_tick"};
    bool m_running = false;
    bool m_resuming_events = false;
    bool m_carry_ready = false; // set only when a real tick yielded with ready work
    bool m_reset_requested = false;
    bool m_stop_after_tick = false;
    Tick_Event_Bus m_events;
    std::uint64_t m_total_ticks = 0;
};

#endif //OPTICRAFT_TICK_H
