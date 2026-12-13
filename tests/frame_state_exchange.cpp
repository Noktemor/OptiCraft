#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

#if __has_include("core/game/Game_Frame_Exchange.h")
#include "core/game/Game_Frame_Exchange.h"
#define OC_FRAME_EXCHANGE_AVAILABLE 1
#else
#define OC_FRAME_EXCHANGE_AVAILABLE 0
#endif

namespace {
int passed = 0;
int total = 0;
void check(std::string_view name, bool result) {
    ++total;
    if (result) ++passed;
    std::cout << (result ? "PASS " : "FAIL ") << name << '\n';
}
}
int main() {
#if OC_FRAME_EXCHANGE_AVAILABLE
    static_assert(std::is_trivially_copyable_v<Game_Player_Frame_Status>);
    Game_Frame_Exchange exchange;
    check("initial view is absent", !exchange.acquire());
    Game_Frame_View first;
    first.visual_feet = {11.f, 22.f, 33.f};
    first.visual_eye_height = 1.65f;
    first.logical_eye = {11.f, 23.65f, 33.f};
    first.front = {0.f, 0.f, -1.f};
    first.simulation_tick = 40;
    exchange.publish(first);
    auto held = exchange.acquire();
    check("coherent player fields", held && held->visual_feet[1] == 22.f &&
          held->logical_eye[1] == 23.65f && held->simulation_tick == 40);
    const auto old_epoch = held->world_generation;
    Game_Frame_View next = first;
    next.visual_feet[0] = 99.f;
    next.simulation_tick = 41;
    exchange.publish(next);
    check("old readers keep previous immutable version", held && held->visual_feet[0] == 11.f &&
          exchange.acquire()->visual_feet[0] == 99.f);
    exchange.invalidate();
    check("world invalidation removes current view", !exchange.acquire());
    check("in-flight reader survives world reset", held && held->simulation_tick == 40);
    exchange.publish(first);
    check("new world uses a newer generation", exchange.acquire()->world_generation == old_epoch + 1);

    constexpr int count = 40'000;
    std::atomic<bool> stop = false;
    std::atomic<bool> start = false;
    std::atomic<int> ready = 0;
    std::atomic<bool> failed = false;
    std::atomic<int> observed = 0;
    Game_Frame_View starter;
    starter.visual_feet = {0.f, 1.f, 2.f};
    exchange.publish(starter);
    std::vector<std::thread> readers;
    for (int r = 0; r < 4; ++r) {
        readers.emplace_back([&] {
            ready.fetch_add(1, std::memory_order_release);
            while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
            std::uint64_t last_tick = 0;
            while (!stop.load(std::memory_order_acquire)) {
                auto frame = exchange.acquire();
                if (!frame) continue;
                const auto i = frame->simulation_tick;
                const bool same = frame->visual_feet[0] == float(i) &&
                                  frame->visual_feet[1] == float(i + 1) &&
                                  frame->visual_feet[2] == float(i + 2) &&
                                  frame->logical_eye[0] == float(i * 2) &&
                                  frame->front[0] == float(i * 3);
                if (!same || i < last_tick) failed.store(true, std::memory_order_relaxed);
                last_tick = i;
                observed.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    while (ready.load(std::memory_order_acquire) != 4) std::this_thread::yield();
    start.store(true, std::memory_order_release);
    for (std::uint64_t i = 1; i <= count; ++i) {
        Game_Frame_View f;
        f.visual_feet = {float(i), float(i+1), float(i+2)};
        f.logical_eye = {float(i*2), 0.f, 0.f};
        f.front = {float(i*3), 0.f, 0.f};
        f.simulation_tick = i;
        exchange.publish(f);
    }
    stop.store(true, std::memory_order_release);
    for (auto& t : readers) t.join();
    check("4 concurrent readers never see torn snapshots", !failed.load() && observed.load() > 0);
    check("last published revision is visible", exchange.acquire()->simulation_tick == count);

    // Publication overhead, not a comparison to a direct non-thread-safe read.
    constexpr int samples = 150'000;
    Game_Frame_View frame;
    auto begin = std::chrono::steady_clock::now();
    for (int i = 1; i <= samples; ++i) {
        frame.simulation_tick = static_cast<std::uint64_t>(i);
        exchange.publish(frame);
    }
    const auto published_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - begin).count();
    begin = std::chrono::steady_clock::now();
    std::uint64_t sink = 0;
    for (int i = 0; i < samples; ++i) sink += exchange.acquire()->simulation_tick;
    const auto read_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - begin).count();
    check("acquire retains complete published data", sink == std::uint64_t(samples)*samples);
    check("snapshot is detached from caller stack", exchange.acquire()->simulation_tick == samples);
    std::cout << "BENCH publish_us=" << published_ms*1000/samples
              << " acquire_us=" << read_ms*1000/samples << '\n';
#else
    // This version predates the immutable frame exchange. These are missing
    // architectural properties, NOT failed simulations of its implementation.
    for (auto name: {"initial view is absent", "coherent player fields",
         "old readers keep previous immutable version", "world invalidation removes current view",
         "in-flight reader survives world reset", "new world uses a newer generation",
         "4 concurrent readers never see torn snapshots", "last published revision is visible",
         "acquire retains complete published data", "snapshot is detached from caller stack"})
        check(name, false);
    std::cout << "BENCH unavailable (no immutable frame exchange in baseline)\n";
#endif
    std::cout << "RESULT " << passed << '/' << total << '\n';
    return passed == total ? 0 : 1;
}
