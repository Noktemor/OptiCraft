// Thread-pool concurrency and failure-isolation regressions (no graphics dependencies).
#include "utils/concurrency/Render_Worker_Pool.h"
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
static bool expect(bool ok, const char* message) {
    std::cout << (ok ? "PASS " : "FAIL ") << message << '\n';
    return ok;
}

static bool basic() {
    Render_Worker_Pool pool(2);
    std::array<std::atomic<int>, 1024> seen{};
    pool.parallel_for(seen.size(), 1, [&](std::size_t index) {
        seen[index].fetch_add(1, std::memory_order_relaxed);
    });
    bool correct = true;
    for (auto& count : seen) correct &= count.load() == 1;
    correct &= pool.worker_count() == 2;
    bool serial = false;
    pool.parallel_for(1, 10, [&](std::size_t index) { serial = index == 0; });
    return expect(correct && serial, "basic dispatch each item exactly once");
}

static bool nested() {
    Render_Worker_Pool pool(2);
    std::atomic<int> outer{0}, inner{0};
    pool.parallel_for(128, 1, [&](std::size_t index) {
        outer.fetch_add(1, std::memory_order_relaxed);
        if (index < 12) {
            pool.parallel_for(23, 1, [&](std::size_t) {
                inner.fetch_add(1, std::memory_order_relaxed);
            });
        }
    });
    return expect(outer == 128 && inner == 12 * 23,
                  "nested dispatch from caller and worker threads terminates without deadlock");
}

static bool concurrent() {
    Render_Worker_Pool pool(2);
    constexpr int clients = 4, rounds = 80, count = 128;
    std::array<std::atomic<int>, clients> failed{};
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (int client = 0; client < clients; ++client) {
        threads.emplace_back([&, client] {
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
            for (int round = 0; round < rounds; ++round) {
                std::array<std::atomic<int>, count> seen{};
                pool.parallel_for(count, 1, [&](std::size_t index) {
                    seen[index].fetch_add(1, std::memory_order_relaxed);
                    if ((index & 7) == 0) std::this_thread::yield();
                });
                for (auto& item : seen) if (item.load() != 1) failed[client].fetch_add(1);
            }
        });
    }
    while (ready.load(std::memory_order_acquire) != clients) std::this_thread::yield();
    go.store(true, std::memory_order_release);
    for (auto& thread : threads) thread.join();
    bool correct = true;
    for (auto& result : failed) correct &= result.load() == 0;
    return expect(correct, "four concurrent submitters: no lost, repeated or late work");
}

static bool exceptions() {
    Render_Worker_Pool pool(2);
    const auto caller = std::this_thread::get_id();
    bool caught = false;
    try {
        pool.parallel_for(10000, 1, [&](std::size_t) {
            if (std::this_thread::get_id() != caller) throw std::runtime_error("worker failure");
            std::this_thread::sleep_for(1ms);
        });
    } catch (const std::runtime_error& error) {
        caught = std::string(error.what()) == "worker failure";
    }
    std::array<std::atomic<int>, 512> seen{};
    pool.parallel_for(seen.size(), 1, [&](std::size_t i) { ++seen[i]; });
    bool reused = true;
    for (auto& count : seen) reused &= count.load() == 1;
    return expect(caught && reused, "worker exception propagates; pool remains reusable");
}

static bool benchmark() {
    Render_Worker_Pool pool(2);
    constexpr int repeats = 400;
    std::atomic<std::uint64_t> sink{0};
    const auto start = std::chrono::steady_clock::now();
    for (int r = 0; r < repeats; ++r) {
        pool.parallel_for(1024, 1, [&](std::size_t i) {
            if ((i % 128) == 0) sink.fetch_add(i + 1, std::memory_order_relaxed);
        });
    }
    const auto us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    std::cout << "BENCH_POOL_1024_US_PER_BATCH " << us / repeats << '\n';
    return expect(sink.load() != 0, "benchmark work completed");
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string mode = argv[1];
    if (mode == "basic") return basic() ? 0 : 1;
    if (mode == "cpu-plan") {
        const auto hw=available_cpu_threads();
        std::cout << "AVAILABLE_CPU " << hw << " CHUNK_WORKERS " << chunk_pool_workers(hw)
                  << " FRAME_WORKERS_PER_POOL " << frame_pool_workers(hw) << '\n';
        bool good=expect(hw>=1,"at least one CPU") && expect(chunk_pool_workers(12)==6,"12 CPUs reserve two owners and four pool workers");
        for(unsigned n=1;n<=256;++n){
            const auto chunks=chunk_pool_workers(n), frame=frame_pool_workers(n);
            good &= chunks>=2 && chunks<=16 && frame<=2;
            if(n>=4) good &= chunks+2*frame+2<=n;
        }
        Render_Worker_Pool pool;
        good &= expect(pool.worker_count()==frame_pool_workers(hw),"default pool follows CPU plan");
        return expect(good,"CPU plan bounded across 256 CPU counts")?0:1;
    }
    if (mode == "nested") return nested() ? 0 : 1;
    if (mode == "concurrent") return concurrent() ? 0 : 1;
    if (mode == "exceptions") return exceptions() ? 0 : 1;
    if (mode == "benchmark") return benchmark() ? 0 : 1;
    return 2;
}
