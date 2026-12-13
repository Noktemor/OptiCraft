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
    if (!std::isfinite(frame_dt) || !std::isfinite(speed) || frame_dt < 0 || speed <= 0) return 0;
    // Keep short stalls as debt instead of silently slowing the whole simulation.
    // Bound the debt after long stalls, preserving the fractional interpolation step.
    const double elapsed = frame_dt * std::min(speed, 100.0);
    const double total = m_accumulator + elapsed;
    const double due = std::floor(total / Tick::STEP + 1e-10);
    if (due > Tick::MAX_BACKLOG) {
        const double discarded = due - Tick::MAX_BACKLOG;
        const auto room = UINT64_MAX - m_dropped_ticks;
        m_dropped_ticks += discarded >= static_cast<double>(room) ? room : static_cast<std::uint64_t>(discarded);
        m_accumulator = Tick::MAX_BACKLOG * Tick::STEP +
            (std::isfinite(due) && due < 4503599627370496.0
                ? std::clamp(total - due * Tick::STEP, 0.0, std::nextafter(Tick::STEP, 0.0)) : 0.0);
    } else m_accumulator = total;
    const int ticks = std::min(Tick::MAX_PER_FRAME, static_cast<int>(backlog_ticks()));
    m_accumulator = std::max(0.0, m_accumulator - ticks * Tick::STEP);
    return ticks;
}

void Tick_Clock::return_unexecuted(int ticks) {
    if (ticks > 0) m_accumulator += ticks * Tick::STEP;
}

unsigned Tick_Clock::backlog_ticks() const {
    return static_cast<unsigned>(std::floor(m_accumulator / Tick::STEP + 1e-10));
}

float Tick_Clock::alpha() const {
    // While catching up, display the newest completed physics pose.
    return static_cast<float>(std::clamp(m_accumulator / Tick::STEP, 0.0, 1.0));
}

void Tick_Clock::reset() {
    m_accumulator = 0.0f;
}

// --- Tick_Scheduler ---------------------------------------------------------------------

void Tick_Scheduler::add(const std::string& name, Tick_Phase phase, int order, System_Fn fn) {
    // Systems are registered by the owner outside a tick. Mutation here can
    // reallocate the vector while an executing callback still lives in it.
    if (m_running) throw std::logic_error("Cannot register a system during a tick");
    if (!fn) throw std::invalid_argument("Missing tick system callback");
    m_systems.push_back(Entry{name, phase, order, std::move(fn), Timing{name}});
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
    // A nested frame would corrupt the active tick and event delivery order.
    // This guard is for single-owner reentrancy, NOT concurrent cross-thread calls.
    if (m_running) throw std::logic_error("Tick_Scheduler::run_frame is reentrant");
    if (has_carried_events()) {
        defer_frame_for_event_delivery(frame_dt);
        return 0;
    }
    sort_if_needed();
    const int ticks = m_clock.advance(frame_dt, m_speed);
    const auto start = std::chrono::steady_clock::now();
    int completed = 0;
    bool reset = false;
    while (completed < ticks) {
        run_one_tick();
        ++completed;
        if (m_reset_requested) { m_reset_requested = false; reset = true; m_stop_after_tick=false; break; }
        if (m_stop_after_tick) { m_stop_after_tick=false; break; }
        if (m_carry_ready) break;
        // Catch-up is opportunistic; a tick itself is never interrupted halfway.
        if (std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(45)) break;
    }
    if (!reset) m_clock.return_unexecuted(ticks - completed);
    return completed;
}

void Tick_Scheduler::defer_frame_for_event_delivery(double frame_dt) {
    if (m_running) throw std::logic_error("Cannot defer a running tick");
    // No new producers while the previous tick still owes deliveries.
    // Retain fixed-step debt, and use only one extra slice in this frame.
    m_clock.return_unexecuted(m_clock.advance(frame_dt,m_speed));
    service_ready_events();
}

bool Tick_Scheduler::service_ready_events() {
    if (m_running) throw std::logic_error("Cannot resume event delivery from a tick callback");
    if (!m_events.has_ready()) {m_carry_ready=false;return true;}
    m_running=true;
    m_resuming_events=true;
    try {
        m_events.renew_delivery_budget();
        flush_events();
    } catch (...) {
        m_running=false;
        m_resuming_events=false;
        m_carry_ready=false;
        m_reset_requested=false;
        m_stop_after_tick=false;
        m_events.clear();
        m_clock.reset();
        throw;
    }
    m_running=false;
    m_resuming_events=false;
    m_reset_requested=false;
    m_stop_after_tick=false;
    m_carry_ready=m_events.has_ready();
    return !m_carry_ready;
}

void Tick_Scheduler::record_time(Timing& timing, std::chrono::steady_clock::time_point start) {
    const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
    ++timing.calls;
    timing.total_ms += elapsed;
    timing.max_ms = std::max(timing.max_ms, elapsed);
}

std::vector<Tick_Scheduler::Timing> Tick_Scheduler::take_timings() {
    std::vector<Timing> result;
    if (!m_timing_enabled) return result;
    const auto take = [&](Timing& value) {
        if (value.calls) result.push_back(value);
        value.calls=0; value.total_ms=0; value.max_ms=0;
    };
    for(auto& system:m_systems) take(system.timing);
    take(m_event_timing); take(m_tick_timing);
    std::stable_sort(result.begin(),result.end(),[](const Timing& a,const Timing& b){return a.max_ms>b.max_ms;});
    return result;
}

void Tick_Scheduler::flush_events() {
    if (!m_timing_enabled) { m_events.flush(); return; }
    const auto start=std::chrono::steady_clock::now();
    m_events.flush();
    record_time(m_event_timing,start);
}

void Tick_Scheduler::run_one_tick() {
    const auto tick_start=m_timing_enabled?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    m_running = true;
    try {
        m_events.begin_tick(m_total_ticks + 1);
        flush_events();
        Tick_Phase phase = Tick_Phase::Input;
        for (auto& system : m_systems) {
            if (m_reset_requested) break;
            if (system.phase != phase) {
                flush_events();
                phase = system.phase;
                if (m_reset_requested) break;
            }
            if (m_timing_enabled) {
                const auto start=std::chrono::steady_clock::now();
                system.fn(Tick::SECONDS);
                record_time(system.timing,start);
            } else system.fn(Tick::SECONDS);
        }
        if (!m_reset_requested) flush_events();
        ++m_total_ticks;
        m_carry_ready=m_events.has_ready();
    } catch (...) {
        // A worker-pool callback or event handler can now propagate an exception.
        // Never expose a permanently 'running' scheduler or stale partial event
        // batch to a caller that catches it. This does NOT roll back mutations
        // already performed by other systems during the interrupted tick.
        m_running = false;
        m_reset_requested = false;
        m_stop_after_tick = false;
        m_carry_ready = false;
        m_events.clear();
        m_clock.reset();
        throw;
    }
    m_running = false;
    if (m_timing_enabled) record_time(m_tick_timing,tick_start);
}

void Tick_Scheduler::reset() {
    m_stop_after_tick=false;
    m_carry_ready=false;
    m_clock.reset();
    m_events.clear();
    if (m_running) m_reset_requested = true;
}
