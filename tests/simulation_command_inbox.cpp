#include "core/game/Tick.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>

#if __has_include("core/game/Simulation_Command_Inbox.h")
#include "core/game/Simulation_Command_Inbox.h"
#define HAS_COMMAND_INBOX 1
#else
#define HAS_COMMAND_INBOX 0
#endif

namespace {
int passed = 0, total = 0;
void check(std::string_view label, bool okay) {
    ++total; passed += okay;
    std::cout << (okay ? "PASS " : "FAIL ") << label << '\n';
}
struct Message { int id; };
}

int main() {
    // Old Tick_Event_Bus must retain its correct owner-thread FIFO semantics.
    Tick_Event_Bus bus;
    std::vector<int> delivered;
    bus.subscribe<Message>([&](const Message& message) { delivered.push_back(message.id); });
    for (int i = 0; i < 30; ++i) bus.emit(Message{i});
    check("existing bus holds events until tick", delivered.empty());
    check("existing bus pending count", bus.pending() == 30);
    bus.begin_tick(1); bus.flush();
    check("existing bus FIFO unchanged", delivered.size() == 30 &&
        std::is_sorted(delivered.begin(), delivered.end()) && delivered.back() == 29);
    check("existing bus clears after delivery", bus.pending() == 0);

#if HAS_COMMAND_INBOX
    using Inbox = Simulation_Command_Inbox;
    Inbox queue;
    const auto token = queue.ticket();
    check("initial queue empty", queue.pending() == 0);
    check("post accepted", queue.post(token, "time set 123") == Inbox::Post_Result::Accepted);
    auto first = queue.take();
    check("command text preserved", first.size() == 1 && first[0].line == "time set 123");
    check("queue empties after take", queue.pending() == 0);
    check("generation retained by command", first[0].generation == token.generation);
    const auto start_sequence = first[0].sequence;

    for (int i=0; i<200; ++i) {
        if (queue.post(token, "cmd:" + std::to_string(i)) != Inbox::Post_Result::Accepted) return 3;
    }
    auto batch = queue.take();
    check("default batch capped at 64", batch.size() == Inbox::k_tick_budget && queue.pending() == 136);
    bool sequential = true;
    for (std::size_t i=0; i<batch.size(); ++i)
        sequential &= batch[i].sequence == start_sequence + 1 + i && batch[i].line == "cmd:" + std::to_string(i);
    check("FIFO and monotonically assigned sequences", sequential);
    check("partial batch limit applied", queue.take(5).size() == 5 && queue.pending() == 131);
    check("zero batch does not consume", queue.take(0).empty() && queue.pending() == 131);
    queue.reset_world();
    check("reset clears world commands", queue.pending() == 0);
    check("old token is rejected", queue.post(token, "stale") == Inbox::Post_Result::Stale_World);
    check("old generation no longer current", !queue.is_current(first[0].generation));
    const auto current = queue.ticket();
    check("new generation is different", current.generation != token.generation);
    check("new world accepts commands", queue.post(current, "new world") == Inbox::Post_Result::Accepted);
    check("old handle remains valid after reset", first[0].line == "time set 123");
    check("overlong line explicitly rejected", queue.post(current, std::string(Inbox::k_max_line_bytes + 1, 'x')) == Inbox::Post_Result::Too_Long);
    check("failed input does not enqueue", queue.pending() == 1);

    Inbox bounded;
    const auto bt = bounded.ticket();
    bool accepted_all = true;
    for (std::size_t i=0; i<Inbox::k_capacity; ++i)
        accepted_all &= bounded.post(bt, "x") == Inbox::Post_Result::Accepted;
    check("capacity accepts exactly 4096", accepted_all && bounded.pending() == Inbox::k_capacity);
    check("queue reports saturation rather than dropping", bounded.post(bt, "overflow") == Inbox::Post_Result::Queue_Full);
    auto released = bounded.take(2);
    check("draining releases capacity", released.size() == 2 && bounded.post(bt, "again") == Inbox::Post_Result::Accepted);
    bounded.reset_world();
    check("clear releases capacity", bounded.pending() == 0);

    Inbox parallel;
    const auto pt = parallel.ticket();
    constexpr int producers = 4, per_producer = 512;
    std::atomic<bool> go = false;
    std::atomic<int> accepted = 0;
    std::vector<std::thread> threads;
    for (int worker=0; worker<producers; ++worker) {
        threads.emplace_back([&, worker] {
            while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
            for (int index=0; index<per_producer; ++index)
                if (parallel.post(pt, std::to_string(worker) + ":" + std::to_string(index)) == Inbox::Post_Result::Accepted)
                    accepted.fetch_add(1, std::memory_order_relaxed);
        });
    }
    go.store(true, std::memory_order_release);
    for (auto& thread : threads) thread.join();
    auto all = parallel.take(3000);
    check("concurrent producers never lose accepted commands", accepted == 2048 && all.size() == 2048);
    bool ordered = true;
    std::unordered_set<std::string> unique;
    std::uint64_t last_sequence = 0;
    for (const auto& cmd : all) {
        ordered &= cmd.sequence > last_sequence;
        last_sequence = cmd.sequence;
        unique.insert(cmd.line);
    }
    check("global FIFO ordering across producers", ordered);
    check("exactly once payloads across producers", unique.size() == 2048);

    Inbox tick_queue;
    const auto qt = tick_queue.ticket();
    std::vector<std::string> executed;
    tick_queue.post(qt, "a"); tick_queue.post(qt, "b");
    auto tick_one = tick_queue.take(2);
    // A command posted during execution must not enter the same batch.
    for (auto& cmd : tick_one) {
        executed.push_back(cmd.line);
        if (cmd.line == "a") tick_queue.post(qt, "c");
    }
    check("enqueues during execution are deferred", executed == std::vector<std::string>({"a", "b"}) && tick_queue.pending() == 1);
    auto tick_two = tick_queue.take();
    check("next tick sees deferred command", tick_two.size() == 1 && tick_two[0].line == "c");

    tick_queue.post(qt, "close_world"); tick_queue.post(qt, "should_not_run");
    auto reset_batch = tick_queue.take(2);
    bool stale_executed = false;
    for (auto& cmd: reset_batch) {
        if (!tick_queue.is_current(cmd.generation)) break;
        if (cmd.line == "close_world") tick_queue.reset_world();
        else stale_executed = true;
    }
    check("world change skips stale commands in already taken batch", !stale_executed);

    // Confirm the mailbox dispatches into actual Tick_Scheduler::Input, not
    // asynchronously on the producer threads or on a renderer thread.
    Tick_Scheduler scheduler;
    Inbox hook;
    auto ht = hook.ticket();
    std::vector<std::string> trace;
    scheduler.add("commands", Tick_Phase::Input, -110, [&](float) {
        for (auto& c: hook.take()) if (hook.is_current(c.generation)) trace.push_back(c.line);
    });
    scheduler.add("physics", Tick_Phase::Physics, 0, [&](float) { trace.push_back("physics"); });
    hook.post(ht, "hello");
    check("no command executes before tick", trace.empty());
    check("input commands execute ahead of physics", scheduler.run_frame(Tick::STEP) == 1 &&
        trace == std::vector<std::string>({"hello", "physics"}));
    check("no command repeats in later tick", scheduler.run_frame(Tick::STEP) == 1 &&
        trace == std::vector<std::string>({"hello", "physics", "physics"}));

    std::cout << "BENCHING mailbox standalone (not game TPS)\n";
    Inbox bench;
    auto bt2 = bench.ticket();
    constexpr int iterations = 100000;
    auto started = std::chrono::steady_clock::now();
    for (int i=0; i<iterations; ++i) {
        bench.post(bt2, "time set 0");
        bench.take(1);
    }
    const auto elapsed = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-started).count();
    std::cout << "BENCH mailbox_post_take_us=" << elapsed / iterations << '\n';
#else
    // The baseline has no simulation-owned, generation-aware, thread-safe
    // ingress. These checks report missing functionality, not a fake race test.
    for (const char* name : {
        "initial queue empty", "post accepted", "command text preserved", "queue empties after take",
        "generation retained by command", "default batch capped at 64",
        "FIFO and monotonically assigned sequences", "partial batch limit applied",
        "zero batch does not consume", "reset clears world commands", "old token is rejected",
        "old generation no longer current", "new generation is different",
        "new world accepts commands", "old handle remains valid after reset",
        "overlong line explicitly rejected", "failed input does not enqueue",
        "capacity accepts exactly 4096", "queue reports saturation rather than dropping",
        "draining releases capacity", "clear releases capacity",
        "concurrent producers never lose accepted commands", "global FIFO ordering across producers",
        "exactly once payloads across producers", "enqueues during execution are deferred",
        "next tick sees deferred command", "world change skips stale commands in already taken batch",
        "no command executes before tick", "input commands execute ahead of physics",
        "no command repeats in later tick"}) check(name, false);
    std::cout << "BENCH missing mailbox in baseline\n";
#endif
    std::cout << "RESULT " << passed << '/' << total << '\n';
    return passed == total ? 0 : 1;
}
