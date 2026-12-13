#include "core/game/Tick.h"
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

int passed = 0, total = 0;
void check(std::string_view name, bool ok) {
    ++total;
    passed += ok;
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
}
struct Example { int id; };
int main() {
    Tick_Scheduler scheduler;
    bool fail_once = true;
    int completed = 0;
    scheduler.add("pre", Tick_Phase::Pre, 0, [&](float) {
        if (fail_once) { fail_once = false; scheduler.events().emit(Example{7});
            throw std::runtime_error("deliberate worker failure"); }
        ++completed;
    });
    bool exception_propagated = false;
    try { scheduler.run_frame(Tick::STEP); }
    catch (const std::runtime_error&) { exception_propagated = true; }
    check("system exception propagates", exception_propagated);
    check("running flag is cleared", !scheduler.in_tick());
    check("failed tick is not counted", scheduler.total_ticks() == 0);
    check("partial event queue discarded", scheduler.events().pending() == 0);
    check("clock debt removed after failed tick", scheduler.backlog_ticks() == 0);
    check("scheduler can run after handled failure", scheduler.run_frame(Tick::STEP) == 1 && completed == 1);

    Tick_Scheduler with_events;
    bool throw_in_handler = true;
    with_events.events().subscribe<Example>([&](const Example&) {
        if (throw_in_handler) { throw_in_handler = false; throw std::logic_error("handler failure"); }
    });
    with_events.events().emit(Example{3});
    bool event_exception = false;
    try { with_events.run_frame(Tick::STEP); }
    catch (const std::logic_error&) { event_exception = true; }
    check("event handler exception propagates", event_exception);
    check("event failure leaves scheduler idle", !with_events.in_tick());
    check("event failure clears partial deliveries", with_events.events().pending() == 0);
    check("event failure permits next valid tick", with_events.run_frame(Tick::STEP) == 1);
    Tick_Scheduler worker_exception;
    bool first_worker = true;
    worker_exception.add("parallel", Tick_Phase::Simulate, 0, [&](float) {
        Tick::parallel_for(32, 1, [&](std::size_t i) {
            if (first_worker && i == 13) throw std::runtime_error("worker callback failure");
        });
        first_worker = false;
    });
    bool worker_failure_propagated = false;
    try { worker_exception.run_frame(Tick::STEP); }
    catch (const std::runtime_error&) { worker_failure_propagated = true; first_worker = false; }
    check("worker pool error reaches the scheduler", worker_failure_propagated);
    check("worker error does not poison running flag", !worker_exception.in_tick());
    check("worker error permits the next frame", worker_exception.run_frame(Tick::STEP) == 1);

    Tick_Scheduler nested;
    bool first_nested = true;
    nested.add("recursive", Tick_Phase::Simulate, 0, [&](float) {
        if (first_nested) { first_nested = false; nested.run_frame(Tick::STEP); }
    });
    bool nested_blocked = false;
    try { nested.run_frame(Tick::STEP); }
    catch (const std::logic_error&) { nested_blocked = true; }
    check("nested run_frame rejected", nested_blocked);
    check("nested attempt does not commit an extra tick", nested.total_ticks() == 0);
    // Compare safe deterministic reproductions on both old and new implementations.
    Tick_Event_Bus bus;
    std::vector<int> order;
    bus.subscribe<Example>([&](const Example& e) {
        order.push_back(e.id * 10 + 1);
        if (e.id == 1) { bus.emit(Example{2}); bus.flush(); }
    });
    bus.subscribe<Example>([&](const Example& e) { order.push_back(e.id * 10 + 2); });
    bus.emit(Example{1}); bus.begin_tick(1); bus.flush();
    check("nested flush preserves complete event order", order == std::vector<int>{11,12,21,22});
    check("nested flush drains exactly once", bus.pending() == 0 && bus.stats().delivered == 2);
    check("bus is not copyable or movable", !std::is_copy_constructible_v<Tick_Event_Bus> && !std::is_move_constructible_v<Tick_Event_Bus>);
    check("scheduler is not copyable or movable", !std::is_copy_constructible_v<Tick_Scheduler> && !std::is_move_constructible_v<Tick_Scheduler>);

    Tick_Event_Bus registration;
    struct Other { int value; };
    bool subscribe_rejected = false, begin_rejected = false;
    registration.subscribe<Example>([&](const Example&) {
        try { registration.subscribe<Other>([](const Other&) {}); }
        catch (const std::logic_error&) { subscribe_rejected = true; }
        try { registration.begin_tick(2); }
        catch (const std::logic_error&) { begin_rejected = true; }
    });
    registration.emit(Example{1}); registration.begin_tick(1); registration.flush();
    check("subscription during delivery rejected", subscribe_rejected);
    check("recursive begin_tick cannot refresh budget", begin_rejected);
    bool null_handler_rejected = false;
    try { registration.subscribe<Other>({}); }
    catch (const std::invalid_argument&) { null_handler_rejected = true; }
    check("empty event callback rejected at registration", null_handler_rejected);

    Tick_Scheduler registration_scheduler;
    bool add_rejected = false, unexpected_system_ran = false;
    registration_scheduler.events().subscribe<Example>([&](const Example&) {
        // First flush precedes iteration, making the old unsafe API test deterministic.
        try { registration_scheduler.add("late", Tick_Phase::Post, 0, [&](float) { unexpected_system_ran = true; }); }
        catch (const std::logic_error&) { add_rejected = true; }
    });
    registration_scheduler.events().emit(Example{1}); registration_scheduler.run_frame(Tick::STEP);
    check("system registration during tick rejected", add_rejected && !unexpected_system_ran);
    bool null_system_rejected = false;
    try { registration_scheduler.add("empty", Tick_Phase::Post, 0, {}); }
    catch (const std::invalid_argument&) { null_system_rejected = true; }
    check("empty system rejected at registration", null_system_rejected);

    Tick_Event_Bus recovery;
    bool first = true; int recovered = 0;
    recovery.subscribe<Example>([&](const Example&) { if (first) { first = false; throw std::runtime_error("delivery failure"); } ++recovered; });
    recovery.emit(Example{1}); recovery.begin_tick(1);
    try { recovery.flush(); } catch (const std::runtime_error&) {}
    recovery.clear(); recovery.emit(Example{2}); recovery.begin_tick(2); recovery.flush();
    check("dispatcher ownership released after exception", recovered == 1);

    // Only exercise mutation of the currently executing container when the
    // non-copyable contract identifies the guarded implementation.
    if constexpr (!std::is_copy_constructible_v<Tick_Event_Bus>) {
        Tick_Event_Bus self;
        bool blocked = false;
        self.subscribe<Example>([&](const Example&) {
            try { self.subscribe<Example>([](const Example&){}); }
            catch (const std::logic_error&) { blocked = true; }
        });
        self.emit(Example{1}); self.begin_tick(1); self.flush();
        check("active handler vector protected", blocked);
        Tick_Scheduler active;
        bool active_blocked = false;
        active.add("current", Tick_Phase::Simulate, 0, [&](float) {
            try { active.add("new", Tick_Phase::Post, 0, [](float){}); }
            catch (const std::logic_error&) { active_blocked = true; }
        });
        active.run_frame(Tick::STEP);
        check("active system vector protected", active_blocked && active.system_count() == 1);
    }
    std::cout << "RESULT " << passed << '/' << total << '\n';
    return passed == total ? 0 : 1;
}
