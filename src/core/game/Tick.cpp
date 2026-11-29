//
// Created by noktemor on 14.10.2026.
//

//
// Tick.cpp — реализация часов тиков и планировщика. Описание — в Tick.h.
//
#include "core/game/Tick.h"

#include <algorithm>
#include <chrono>
#include "utils/concurrency/Render_Worker_Pool.h"

void Tick::parallel_for(std::size_t count, std::size_t grain, const std::function<void(std::size_t)>& fn) {
    if (!count) return;
    grain = std::max<std::size_t>(1, grain);
    if (count <= grain) { for (std::size_t i=0; i<count; ++i) fn(i); return; }
    static Render_Worker_Pool pool;
    pool.parallel_for((count + grain - 1) / grain, 2, [&](std::size_t batch) {
        for (std::size_t i=batch*grain; i<std::min(count,(batch+1)*grain); ++i) fn(i);
    });
}

// --- Tick_Clock -------------------------------------------------------------------------

int Tick_Clock::advance(double frame_dt, double speed) {
    if (!std::isfinite(frame_dt) || !std::isfinite(speed) || frame_dt <= 0 || speed <= 0) return 0;
    const double elapsed = std::min(frame_dt, 0.25) * std::min(speed, 100.0);
    // Drop wall time beyond the stall clamp; count excess scheduled ticks below.
    m_accumulator += elapsed;
    const auto due = static_cast<unsigned>(std::floor((m_accumulator + 1e-12) / Tick::STEP));
    const int ticks = std::min(Tick::MAX_PER_FRAME, static_cast<int>(due));
    m_dropped_ticks += due - ticks;
    m_accumulator = std::max(0.0, m_accumulator - due * Tick::STEP);
    return ticks;
}

float Tick_Clock::alpha() const {
    return static_cast<float>(m_accumulator / Tick::STEP);
}

void Tick_Clock::reset() {
    m_accumulator = 0.0f;
}

// --- Tick_Scheduler ---------------------------------------------------------------------

void Tick_Scheduler::add(const std::string& name, Tick_Phase phase, int order, System_Fn fn) {
    m_systems.push_back(Entry{name, phase, order, std::move(fn)});
    m_dirty = true;
}

void Tick_Scheduler::sort_if_needed() {
    if (!m_dirty) return;
    std::stable_sort(m_systems.begin(), m_systems.end(), [](const Entry& a, const Entry& b) {
        if (a.phase != b.phase) return a.phase < b.phase;
        return a.order < b.order;
    });
    m_dirty = false;
}

int Tick_Scheduler::run_frame(double frame_dt) {
    sort_if_needed();
    const int ticks = m_clock.advance(frame_dt, m_speed);
    const auto start = std::chrono::steady_clock::now();
    int completed = 0;
    while (completed < ticks) {
        run_one_tick();
        ++completed;
        if (m_reset_requested) { m_reset_requested = false; break; }
        // Catch-up is opportunistic; a tick itself is never interrupted halfway.
        if (std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(45)) break;
    }
    m_dropped_ticks += ticks - completed;
    return completed;
}

void Tick_Scheduler::run_one_tick() {
    m_running = true;
    m_events.begin_tick(m_total_ticks + 1);
    m_events.flush();
    Tick_Phase phase = Tick_Phase::Input;
    for (auto& system : m_systems) {
        if (m_reset_requested) break;
        if (system.phase != phase) {
            m_events.flush();
            phase = system.phase;
            if (m_reset_requested) break;
        }
        system.fn(Tick::SECONDS);
    }
    if (!m_reset_requested) m_events.flush();
    ++m_total_ticks;
    m_running = false;
}

void Tick_Scheduler::reset() {
    m_clock.reset();
    m_events.clear();
    if (m_running) m_reset_requested = true;
}
