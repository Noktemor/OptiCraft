#pragma once
#include <chrono>
#include <cstdint>

// Single simulation owner; sampled independently of FPS or F3 visibility.
class Simulation_Tps_Window final {
public:
    using Clock = std::chrono::steady_clock;
    void invalidate() { initialized_ = false; value_ = 0.f; }
    void reset(std::uint64_t ticks, Clock::time_point now = Clock::now()) {
        mark_ = ticks; start_ = now; initialized_ = true; value_ = 0.f;
    }
    bool sample(std::uint64_t ticks, Clock::time_point now = Clock::now()) {
        if (!initialized_ || ticks < mark_ || now < start_) { reset(ticks, now); return false; }
        const auto seconds = std::chrono::duration<double>(now-start_).count();
        if (seconds < 1.) return false;
        value_ = static_cast<float>(static_cast<double>(ticks-mark_) / seconds);
        mark_ = ticks; start_ = now; return true;
    }
    float value() const { return value_; }
private:
    Clock::time_point start_{};
    std::uint64_t mark_ = 0;
    float value_ = 0.f;
    bool initialized_ = false;
};
