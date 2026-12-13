#pragma once

#include "core/game/Gameplay_Step_View.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

// One control owner (frontend), one callback owner (worker). World lifetime
// operations may run ONLY after quiescent() becomes true. The frontend must
// keep servicing graphics rendezvous until then, not block in join().
// Only latest level/view data crosses here; edge actions use their own inbox.
class Simulation_Worker final {
public:
    using Clock = std::chrono::steady_clock;
    using Step = std::function<bool(Gameplay_Step_Request)>; // false: yield ownership
    enum class State { Stopped, Parked, Running, Parking, Stopping, Failed };
    explicit Simulation_Worker(std::chrono::milliseconds cadence = std::chrono::milliseconds(10))
        : cadence_(std::max(cadence, std::chrono::milliseconds(1))) {}
    Simulation_Worker(const Simulation_Worker&) = delete;
    Simulation_Worker& operator=(const Simulation_Worker&) = delete;
    // Caller must already have drained any graphics rendezvous before destruction.
    ~Simulation_Worker() { request_stop(); if (thread_.joinable()) thread_.join(); }

    void start(Step step) {
        if (!step) throw std::invalid_argument("Missing simulation step");
        std::lock_guard lock(mutex_);
        if (thread_.joinable() || state_ != State::Stopped)
            throw std::logic_error("Simulation worker already started");
        step_ = std::move(step); failure_ = {}; failed_.store(false,std::memory_order_release); state_ = State::Parked;
        try { thread_ = std::thread([this]{ run(); }); }
        catch (...) { state_ = State::Stopped; step_ = {}; throw; }
    }
    bool resume(Gameplay_Step_Request initial) {
        std::lock_guard lock(mutex_);
        if (state_ != State::Parked) return false;
        latest_ = initial; restart_clock_ = true; state_ = State::Running;
        cv_.notify_all(); return true;
    }
    bool submit(Gameplay_Step_Request latest) {
        std::lock_guard lock(mutex_);
        if (state_ != State::Running) return false;
        latest_ = latest; return true;
    }
    void request_park() {
        std::lock_guard lock(mutex_);
        if (state_ == State::Running) state_ = State::Parking;
        cv_.notify_all();
    }
    void request_stop() {
        std::lock_guard lock(mutex_);
        if (state_ != State::Stopped && state_ != State::Failed) state_ = State::Stopping;
        cv_.notify_all();
    }
    // Control-owner barriers for world lifetime changes. Never wait while
    // holding the worker mutex or without pumping graphics rendezvous.
    // A failed callback is NOT safe to checkpoint; preserve the exception.
    template<class Pump> bool park_and_drain(Pump&& pump) {
        require_external_caller();
        request_park();
        drain_until_idle(pump);
        return !failure();
    }
    template<class Pump> bool stop_and_drain(Pump&& pump) {
        require_external_caller();
        request_stop();
        drain_until_idle(pump);
        const bool healthy = !failure();
        if (!join_if_finished()) throw std::logic_error("Simulation stopped without terminal state");
        return healthy;
    }
    State state() const { std::lock_guard lock(mutex_); return state_; }
    bool quiescent() const { std::lock_guard lock(mutex_); return idle(state_); }
    bool wait_quiescent_for(std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, timeout, [this]{ return idle(state_); });
    }
    // Nonblocking readiness check before joining, so graphics pumping can continue.
    // Join is a control-owner operation, not callable from the callback.
    bool join_if_finished() {
        { std::lock_guard lock(mutex_);
          if (state_ != State::Stopped && state_ != State::Failed) return false; }
        if (thread_.joinable()) thread_.join();
        { std::lock_guard lock(mutex_); state_ = State::Stopped; step_ = {}; }
        return true;
    }
    bool has_failed() const noexcept { return failed_.load(std::memory_order_acquire); }
    std::exception_ptr failure() const { std::lock_guard lock(mutex_); return failure_; }
private:
    void require_external_caller() const {
        std::lock_guard lock(mutex_);
        if (thread_.joinable() && thread_.get_id() == std::this_thread::get_id())
            throw std::logic_error("Simulation callback cannot wait for itself");
    }
    template<class Pump> void drain_until_idle(Pump& pump) {
        while (!quiescent()) {
            pump();
            wait_quiescent_for(std::chrono::milliseconds(1));
        }
    }
    static bool idle(State s) { return s == State::Parked || s == State::Stopped || s == State::Failed; }
    void run() {
        std::unique_lock lock(mutex_);
        auto last = Clock::now(), due = last;
        for (;;) {
            if (state_ == State::Stopping) { state_ = State::Stopped; cv_.notify_all(); return; }
            if (state_ == State::Parking) { state_ = State::Parked; cv_.notify_all(); }
            if (state_ == State::Parked) {
                cv_.wait(lock, [this]{ return state_ != State::Parked; }); continue;
            }
            if (restart_clock_) { last = due = Clock::now(); restart_clock_ = false; }
            if (cv_.wait_until(lock, due, [this]{ return state_ != State::Running; })) continue;
            const auto now = Clock::now();
            auto request = latest_;
            request.elapsed = std::chrono::duration<double>(now-last).count();
            request.presentation_delta = static_cast<float>(std::clamp(request.elapsed, 0.0, 0.1));
            last = now; due = now + cadence_;
            lock.unlock();
            bool keep_running;
            try { keep_running = step_(request); }
            catch (...) {
                lock.lock(); failure_ = std::current_exception(); state_ = State::Failed;
                failed_.store(true,std::memory_order_release);
                cv_.notify_all(); return;
            }
            lock.lock();
            if (!keep_running && state_ == State::Running) state_ = State::Parking;
        }
    }
    const std::chrono::milliseconds cadence_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread thread_;
    Step step_;
    Gameplay_Step_Request latest_{};
    State state_ = State::Stopped;
    bool restart_clock_ = false;
    std::exception_ptr failure_;
    std::atomic<bool> failed_{false};
};
