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
    template <typename E>
    void subscribe(std::function<void(const E&)> handler) {
        m_handlers[std::type_index(typeid(E))].push_back(
            [handler](const void* p) { handler(*static_cast<const E*>(p)); });
    }

    template <typename E>
    void emit(E event) {
        m_queue.push_back([this, e = std::move(event)]() mutable { dispatch(e); });
    }

    // Single writer. Events produced during a handler append after already queued events.
    // A feedback loop cannot consume the entire simulation budget or lose its remaining events.
    void flush() {
        while (m_remaining && !m_queue.empty()) {
            auto deliver = std::move(m_queue.front());
            m_queue.pop_front();
            --m_remaining;
            deliver();
        }
    }

    template <typename E> void emit_after(std::uint64_t ticks, E event) {
        m_delayed.emplace(m_tick + std::max<std::uint64_t>(1, ticks),
            [this, e = std::move(event)]() { dispatch(e); });
    }
    void begin_tick(std::uint64_t tick) {
        m_tick = tick;
        m_remaining = 4096;
        while (!m_delayed.empty() && m_delayed.begin()->first <= tick) {
            m_queue.push_back(std::move(m_delayed.begin()->second));
            m_delayed.erase(m_delayed.begin());
        }
    }
    void clear() { m_queue.clear(); m_delayed.clear(); m_remaining = 0; }
    std::size_t pending() const { return m_queue.size() + m_delayed.size(); }

private:
    template <typename E>
    void dispatch(const E& event) {
        auto it = m_handlers.find(std::type_index(typeid(E)));
        if (it == m_handlers.end()) return;
        for (auto& handler : it->second) handler(&event);
    }

    std::unordered_map<std::type_index, std::vector<std::function<void(const void*)>>> m_handlers;
    std::deque<std::function<void()>> m_queue;
    unsigned m_remaining = 4096;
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
    std::uint64_t current_tick() const { return m_total_ticks + (m_running ? 1 : 0); }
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

private:
    struct Entry {
        std::string name;
        Tick_Phase phase;
        int order;
        System_Fn fn;
    };

    void sort_if_needed();
    void run_one_tick();

    Tick_Clock m_clock;
    float m_speed = 1.0f;
    std::vector<Entry> m_systems;
    bool m_dirty = false;
    bool m_running = false;
    bool m_reset_requested = false;
    Tick_Event_Bus m_events;
    std::uint64_t m_total_ticks = 0;
};

#endif //OPTICRAFT_TICK_H
