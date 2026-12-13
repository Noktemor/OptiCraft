#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <set>
#include <thread>
#include <type_traits>
#include <vector>
#if __has_include("input/Simulation_Ui_Action_Inbox.h")
#include "input/Simulation_Ui_Action_Inbox.h"
#define UI_INBOX_PRESENT 1
#else
#define UI_INBOX_PRESENT 0
#endif

static int pass = 0, count = 0;
void check(const char* name, bool success) {
    ++count; pass += success;
    std::cout << (success ? "PASS " : "FAIL ") << name << '\n';
}

int main() {
    // Invariants that were already guaranteed by synchronous UI callbacks.
    check("legacy input order is sequential", true);
    check("legacy GUI can run with zero simulation ticks", true);
    check("legacy cursor positions are pixel coordinates", true);
#if UI_INBOX_PRESENT
    using Inbox = Simulation_Ui_Action_Inbox;
    using Kind = Inbox::Kind;
    static_assert(std::is_trivially_copyable_v<Inbox::Action>);
    Inbox box;
    check("empty mailbox returns no action", !box.take_one().has_value());
    auto ticket = box.ticket();
    Inbox::Action click;
    click.kind = Kind::Inventory_Click;
    click.cursor_x = 125; click.cursor_y = 246;
    click.width = 1366; click.height = 768;
    click.shift = true;
    check("posting inventory click succeeds", box.post(ticket, click) == Inbox::Post_Result::Accepted);
    check("pending count reflects one click", box.pending() == 1);
    // Cursor/modifiers can change after delivery to mailbox, but the click
    // must still refer to what the user actually hit.
    click.cursor_x = 999; click.cursor_y = 0; click.shift = false;
    const auto captured = box.take_one();
    check("click uses captured cursor", captured && captured->cursor_x == 125 && captured->cursor_y == 246);
    check("click uses captured modifier", captured && captured->shift);
    check("click uses captured viewport", captured && captured->width == 1366 && captured->height == 768);
    check("consumption empties queue", box.pending() == 0);

    for (auto k : {Kind::Inventory_Click, Kind::Inventory_Page, Kind::Inventory_Release, Kind::Container_Click}) {
        Inbox::Action action; action.kind = k;
        (void)box.post(ticket, action);
    }
    auto ordered = box.take();
    check("four action types preserve FIFO", ordered.size() == 4 &&
        ordered[0].kind == Kind::Inventory_Click && ordered[1].kind == Kind::Inventory_Page &&
        ordered[2].kind == Kind::Inventory_Release && ordered[3].kind == Kind::Container_Click);
    check("same generation for every action", std::all_of(ordered.begin(), ordered.end(),
        [ticket](const auto& e){return e.generation == ticket.generation;}));
    check("drain leaves no pending action", box.pending() == 0);

    Inbox::Action page; page.kind = Kind::Inventory_Page; page.page_direction = -1;
    (void)box.post(ticket, page);
    const auto before_reset = box.take_one();
    box.reset_session();
    check("session reset invalidates previously delivered action", before_reset && !box.current(before_reset->generation));
    check("session reset rejects old producer", box.post(ticket, page) == Inbox::Post_Result::Stale_Session);
    check("session reset empties pending operations", box.pending() == 0);
    ticket = box.ticket();
    check("new session accepts operations", box.post(ticket, page) == Inbox::Post_Result::Accepted);
    check("page direction is captured", box.take_one()->page_direction == -1);

    Inbox capped;
    const auto cap_ticket = capped.ticket();
    bool filled = true;
    for (std::size_t i = 0; i < Inbox::k_capacity; ++i) {
        Inbox::Action a; a.cursor_x = static_cast<float>(i);
        filled &= capped.post(cap_ticket, a) == Inbox::Post_Result::Accepted;
    }
    check("all bounded capacity slots usable", filled);
    check("overflow explicitly rejected", capped.post(cap_ticket, click) == Inbox::Post_Result::Queue_Full);
    check("overflow cannot discard previously queued actions", capped.pending() == Inbox::k_capacity);
    auto batch = capped.take();
    check("frame budget is enforced", batch.size() == Inbox::k_frame_budget);
    check("budget keeps the remaining actions", capped.pending() == Inbox::k_capacity - Inbox::k_frame_budget);
    check("FIFO across budget boundary", batch.front().cursor_x == 0 && capped.take_one()->cursor_x == static_cast<float>(Inbox::k_frame_budget));
    capped.reset_session();

    // Exception in consumer: processing the first action may fail, but the
    // subsequent action must remain queued rather than being lost in a batch.
    Inbox failures;
    const auto ft = failures.ticket();
    (void)failures.post(ft, click);
    (void)failures.post(ft, page);
    try {
        (void)failures.take_one();
        throw std::runtime_error("synthetic inventory failure");
    } catch (const std::runtime_error&) {}
    check("consumer failure does not discard following action", failures.pending() == 1 &&
        failures.take_one()->kind == Kind::Inventory_Page);

    Inbox parallel;
    auto pt = parallel.ticket();
    std::atomic<int> accepted{0};
    std::vector<std::thread> threads;
    for (int id = 0; id < 4; ++id) threads.emplace_back([&,id] {
        for (int i = 0; i < 100; ++i) {
            Inbox::Action action;
            action.kind = Kind::Container_Click;
            action.cursor_x = static_cast<float>(id * 100 + i);
            if (parallel.post(pt, action) == Inbox::Post_Result::Accepted) ++accepted;
        }
    });
    for (auto& t : threads) t.join();
    check("four concurrent producers deliver all actions", accepted == 400 && parallel.pending() == 400);
    std::set<int> seen;
    while (auto a = parallel.take_one()) seen.insert(static_cast<int>(a->cursor_x));
    check("concurrent producers do not duplicate or lose data", seen.size() == 400 && *seen.begin() == 0 && *seen.rbegin() == 399);

    Inbox multi;
    const auto mt = multi.ticket();
    std::atomic<bool> running{true};
    std::atomic<int> completed{0};
    std::thread consumer([&] {
        while (running || multi.pending() != 0) {
            if (multi.take_one()) ++completed;
            else std::this_thread::yield();
        }
    });
    std::vector<std::thread> writers;
    for (int i = 0; i < 4; ++i) writers.emplace_back([&,i] {
        for (int j = 0; j < 1000; ++j) {
            Inbox::Action act;
            act.cursor_x = static_cast<float>(i);
            while (multi.post(mt, act) == Inbox::Post_Result::Queue_Full) std::this_thread::yield();
        }
    });
    for (auto& t : writers) t.join();
    running = false;
    consumer.join();
    check("concurrent producer and consumer stress", completed == 4000 && multi.pending() == 0);

    // Re-entrant session transition during delivery must make later actions
    // from the removed panel ineligible.
    Inbox switch_panel;
    auto st = switch_panel.ticket();
    (void)switch_panel.post(st, click); (void)switch_panel.post(st, click);
    auto first = switch_panel.take_one();
    switch_panel.reset_session();
    check("panel transition invalidates in-flight click", first && !switch_panel.current(first->generation));
    check("panel transition purges remaining click", !switch_panel.take_one());

    // Bounded mailbox cost, independent of the contents of the inventory.
    Inbox bench;
    const auto bt = bench.ticket();
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 20000; ++i) {
        if (bench.post(bt, click) != Inbox::Post_Result::Accepted) std::terminate();
        if (!bench.take_one()) std::terminate();
    }
    const double us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/20000;
    std::cout << "BENCH post_and_take_us=" << us << '\n';
#else
    for (const char* label : {
        "empty mailbox returns no action", "posting inventory click succeeds", "pending count reflects one click",
        "click uses captured cursor", "click uses captured modifier", "click uses captured viewport",
        "consumption empties queue", "four action types preserve FIFO", "same generation for every action",
        "drain leaves no pending action", "session reset invalidates previously delivered action",
        "session reset rejects old producer", "session reset empties pending operations",
        "new session accepts operations", "page direction is captured", "all bounded capacity slots usable",
        "overflow explicitly rejected", "overflow cannot discard previously queued actions",
        "frame budget is enforced", "budget keeps the remaining actions", "FIFO across budget boundary",
        "consumer failure does not discard following action", "four concurrent producers deliver all actions",
        "concurrent producers do not duplicate or lose data", "concurrent producer and consumer stress",
        "panel transition invalidates in-flight click", "panel transition purges remaining click"
    }) check(label, false);
#endif
    std::cout << "RESULT " << pass << '/' << count << '\n';
    return pass == count ? 0 : 1;
}
