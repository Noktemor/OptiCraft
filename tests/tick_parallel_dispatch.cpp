// Integration of Tick::parallel_for with the shared persistent worker pool.
#include "core/game/Tick.h"
#include <array>
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

static bool check(bool pass, const char* name) {
    std::cout << (pass ? "PASS " : "FAIL ") << name << '\n';
    return pass;
}

int main() {
    bool good = true;
    constexpr int clients = 4, loops = 50, count = 73;
    std::atomic<int> ready{0};
    std::atomic<bool> start{false};
    std::array<std::atomic<int>, clients> failures{};
    std::vector<std::thread> threads;
    for (int thread = 0; thread < clients; ++thread) {
        threads.emplace_back([&, thread] {
            ++ready;
            while (!start.load()) std::this_thread::yield();
            for (int round = 0; round < loops; ++round) {
                std::array<std::atomic<int>, count> marks{};
                Tick::parallel_for(count, 3, [&](std::size_t i) { ++marks[i]; });
                for (auto& mark : marks) if (mark.load() != 1) ++failures[thread];
            }
        });
    }
    while (ready.load() != clients) std::this_thread::yield();
    start = true;
    for (auto& thread : threads) thread.join();
    int failure_count = 0;
    for (auto& count : failures) failure_count += count.load();
    good &= check(!failure_count, "Tick::parallel_for concurrent clients keep their jobs");
    std::atomic<int> nested{0};
    Tick::parallel_for(32, 1, [&](std::size_t i) {
        if (i % 4 == 0) Tick::parallel_for(11, 2, [&](std::size_t) { ++nested; });
    });
    good &= check(nested == 8 * 11, "Tick::parallel_for recursive calls do not overwrite parent jobs");
    return good ? 0 : 1;
}
