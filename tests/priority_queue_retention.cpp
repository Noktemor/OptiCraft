#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <thread>
#include <vector>
static thread_local bool inject = false;
void* operator new(std::size_t n) {
    if (inject) throw std::bad_alloc();
    if (auto p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
template<class Q, class T> void retain(Q& q, T& value, int priority) {
    if constexpr (requires { q.push_retained(value, priority); }) q.push_retained(value, priority);
    else q.push(std::move(value), priority);
}
int main() {
    using Ptr = std::unique_ptr<int>;
    using Queue = Priority_Bucket_Queue<Ptr, 1, 8, 2>;
    int failures = 0, passed = 0, total = 0;
    auto check = [&](bool ok) { ++total; passed += ok; if (!ok) ++failures; };
    // Exhaust overflow storage independently in every priority bucket, then retry
    // the very same move-only payload. This exercises the real production queue.
    for (int priority = 0; priority < 8; ++priority) {
        Queue q;
        int accepted = 0; bool fault = false, retained = false;
        for (int i = 0; i < 10000; ++i) {
            auto item = std::make_unique<int>(i);
            inject = true;
            try { retain(q, item, priority); ++accepted; }
            catch (const std::bad_alloc&) {
                inject = false; fault = true; retained = item && *item == i;
                if (retained) { retain(q, item, priority); ++accepted; }
                break;
            }
            inject = false;
        }
        check(fault); check(retained);
        Ptr out; int count = 0; bool order = true;
        while (q.try_pop(out)) { order &= out && *out == count; ++count; }
        check(count == accepted && order);
    }
    {
        Queue q;
        for (int p = 7; p >= 0; --p) q.push(std::make_unique<int>(p), p);
        Ptr out;
        for (int p = 0; p < 8; ++p) check(q.try_pop(out) && out && *out == p);
        check(!q.try_pop(out));
    }
    constexpr int n = 20000, producers = 4;
    Queue q;
    std::vector<std::atomic<int>> seen(n);
    std::atomic<int> read{0};
    std::atomic<bool> invalid{false}, done{false};
    std::vector<std::thread> workers;
    for (int p = 0; p < producers; ++p) workers.emplace_back([&, p] {
        for (int i = p; i < n; i += producers) {
            auto item = std::make_unique<int>(i);
            // Exercise concurrent failure and retained retry, not just the no-fault ring.
            inject = true;
            try { retain(q, item, i % 8); }
            catch (const std::bad_alloc&) {
                inject = false;
                if (!item || *item != i) { invalid = true; continue; }
                retain(q, item, i % 8);
            }
            inject = false;
        }
    });
    auto consume = [&] {
        Ptr out;
        for (;;) {
            if (q.try_pop(out)) {
                if (!out || *out < 0 || *out >= n) invalid = true;
                else ++seen[*out];
                ++read;
            } else if (done.load()) break;
            else std::this_thread::yield();
        }
    };
    std::thread a(consume), b(consume);
    for (auto& w : workers) w.join();
    done = true; a.join(); b.join();
    bool once = true; for (auto& x : seen) once &= x.load() == 1;
    check(!invalid); check(read == n); check(once);
    std::cout << passed << '/' << total << " checks; concurrent payloads " << read << '/' << n << '\n';
    return failures != 0;
}
