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

    void publication_failed(Clock::time_point now) noexcept { m_due = now + retry_delay; m_busy_deferrals=0; }
    // Max eight brief retries. The next due attempt uses the original
    // blocking barrier so sustained writes cannot starve durable autosave.
    bool opportunistic_checkpoint()const noexcept{return m_busy_deferrals<max_busy_deferrals;}
    void note_checkpoint_busy()noexcept{m_capture_busy=true;}
    bool capture_deferred()const noexcept{return m_capture_busy;}
    // Hint only: existing due/retry and durability rules do not change.
    // Bound the preparation horizon to reduce dirty work at capture.
    bool preparation_due(Clock::time_point now,std::uint64_t world_identity,
                         bool enabled,bool publication_pending) const noexcept {
        return enabled&&!publication_pending&&m_world_identity!=0&&
            m_world_identity==world_identity&&now>=m_due-std::chrono::seconds(2);
    }
    bool ready(Clock::time_point now, std::uint64_t world_identity, bool enabled,
               bool publication_pending) noexcept {
        if (!enabled) { m_world_identity = 0; m_busy_deferrals=0; m_capture_busy=false; return false; }
        if (m_world_identity != world_identity) {
            m_world_identity = world_identity;
            m_busy_deferrals=0; m_capture_busy=false;
            m_due = now + m_period;
            return false;
        }
        if (now < m_due || publication_pending) return false;
        // Даже отклонённая парковка не должна запустить повтор на каждом кадре.
        m_due = now + retry_delay;
        m_capture_busy=false;
        return true;
    }
    void capture_finished(Clock::time_point now, bool accepted, double pause_seconds) noexcept {
        m_pause_seconds += std::max(0., pause_seconds);
        if(accepted){m_due=now+m_period;m_busy_deferrals=0;m_capture_busy=false;}
        else if(m_capture_busy&&m_busy_deferrals<max_busy_deferrals){
            ++m_busy_deferrals;m_due=now+busy_retry;
        }else m_busy_deferrals=0;
    }
    double take_pause_seconds() noexcept { return std::exchange(m_pause_seconds, 0.); }

    static std::chrono::seconds configured_period();

private:
    static constexpr std::chrono::seconds retry_delay{10};
    static constexpr std::chrono::milliseconds busy_retry{200};
    static constexpr unsigned max_busy_deferrals=8;
    unsigned m_busy_deferrals=0;
    bool m_capture_busy=false;
    std::chrono::seconds m_period;
    Clock::time_point m_due{};
    std::uint64_t m_world_identity = 0;
    double m_pause_seconds = 0.;
};
