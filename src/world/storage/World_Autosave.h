#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>

// Таймер привязан к поколению сессии, а не к адресу мира. Не трогает
// I/O и UI: координатор отдельно проверяет разрешение и паркует симуляцию.
class World_Autosave {
public:
    using Clock = std::chrono::steady_clock;
    explicit World_Autosave(std::chrono::seconds period) noexcept : m_period(period) {}

    void publication_failed(Clock::time_point now) noexcept { m_due = now + retry_delay; }
    bool ready(Clock::time_point now, std::uint64_t world_identity, bool enabled,
               bool publication_pending) noexcept {
        if (!enabled) { m_world_identity = 0; return false; }
        if (m_world_identity != world_identity) {
            m_world_identity = world_identity;
            m_due = now + m_period;
            return false;
        }
        if (now < m_due || publication_pending) return false;
        // Даже отклонённая парковка не должна запустить повтор на каждом кадре.
        m_due = now + retry_delay;
        return true;
    }
    void capture_finished(Clock::time_point now, bool accepted, double pause_seconds) noexcept {
        m_pause_seconds += std::max(0., pause_seconds);
        if (accepted) m_due = now + m_period;
    }
    double take_pause_seconds() noexcept { return std::exchange(m_pause_seconds, 0.); }

    static std::chrono::seconds configured_period();

private:
    static constexpr std::chrono::seconds retry_delay{10};
    std::chrono::seconds m_period;
    Clock::time_point m_due{};
    std::uint64_t m_world_identity = 0;
    double m_pause_seconds = 0.;
};
