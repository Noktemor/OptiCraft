#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <vector>
#include <future>
#include <utility>
// Test-only lock injection into the actual admission gate.
#define private public
#include "rendering/vulkan/streaming/GpuOwnedAdmissionBridge.h"
#undef private

using namespace OptiCraft::Vulkan;
struct Request { uint64_t id=0; };
struct MockPrepQueue {
    mutable std::mutex mutex;
    std::vector<uint64_t> accepted;
    size_t cap=8;
    bool stopped=false;
    bool throws=false;
    std::atomic<uint64_t> callbackTouches{0};
    bool try_enqueue(const Request& r) {
        ++callbackTouches;
        std::lock_guard lock(mutex);
        if (throws) throw std::runtime_error("injected enqueue failure");
        if (stopped || accepted.size() >= cap) return false;
        accepted.push_back(r.id);
        return true;
    }
    std::vector<uint64_t> snapshot() const {
        std::lock_guard lock(mutex);
        return accepted;
    }
    void drain() { std::lock_guard lock(mutex);accepted.clear(); }
    void stop() { std::lock_guard lock(mutex);stopped=true;accepted.clear(); }
};
using Bridge = GpuOwnedAdmissionBridge<Request, MockPrepQueue>;
static int checks=0;
#define CHECK(expr) do {if(!(expr)){std::cerr<<"FAIL "<<#expr<<" at "<<__LINE__<<'\n';return 1;}++checks;}while(false)
int main(int argc,char** argv){
    const bool bench=argc>1 && std::string(argv[1])=="--bench";
    auto queue=std::make_shared<MockPrepQueue>();
    auto gate=Bridge::bind(queue);
    const auto cb=Bridge::callback(gate);
    CHECK(!cb({1}));
    CHECK(queue->callbackTouches.load()==0);
    gate->publish(8);
    CHECK(cb({1}));
    CHECK(cb({2}));
    CHECK((queue->snapshot()==std::vector<uint64_t>{1,2}));
    bool acceptedAll=true;
    for(uint64_t i=3;i<=8;++i)acceptedAll &= cb({i});
    CHECK(acceptedAll);
    CHECK(!cb({9}));
    CHECK(gate->remaining()==0);
    CHECK(queue->snapshot().size()==8);
    gate->close();
    CHECK(!cb({10}));
    queue->drain();
    CHECK(!cb({11}));
    gate->publish(1);
    CHECK(cb({12}));
    CHECK(queue->snapshot()==std::vector<uint64_t>{12});
    queue->drain();
    gate->publish(2);
    queue->throws=true;
    CHECK(!cb({13}));
    queue->throws=false;
    CHECK(cb({14}));
    // A copied callback cannot touch a freed runtime or a destroyed queue.
    auto stale=cb;
    gate.reset();
    CHECK(!stale({15}));
    CHECK(queue->snapshot()==std::vector<uint64_t>{14});
    auto gate2=Bridge::bind(queue);
    auto pending=Bridge::callback(gate2);
    gate2->publish(2);
    queue->stop();
    CHECK(!pending({16}));
    auto expired=Bridge::callback(gate2);
    queue.reset();
    CHECK(!expired({17}));
    gate2.reset();
    CHECK(!expired({18}));
    // Rapid admission toggles and concurrent callback holders. No data race,
    // use-after-free, duplicate queue entry or over-admission.
    auto singleQueue=std::make_shared<MockPrepQueue>();
    auto singleGate=Bridge::bind(singleQueue);
    singleGate->publish(1);
    auto singleCallback=Bridge::callback(singleGate);
    std::atomic<int> winners{0};
    std::vector<std::thread> contenders;
    for(int t=0;t<16;++t)contenders.emplace_back([&,t]{if(singleCallback({uint64_t(t+100)}))++winners;});
    for(auto& t:contenders)t.join();
    CHECK(winners.load()==1);
    CHECK(singleQueue->snapshot().size()==1);
    CHECK(singleGate->remaining()==0);
    auto concurrent=std::make_shared<MockPrepQueue>();
    concurrent->cap=9000;
    auto live=Bridge::bind(concurrent);
    live->publish(9000);
    auto send=Bridge::callback(live);
    constexpr int producers=6, each=1200;
    std::vector<std::thread> threads;
    for(int t=0;t<producers;++t)threads.emplace_back([&,t]{
        for(int i=0;i<each;++i){
            const auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(400);
            while(!send({uint64_t(t*each+i+1)})){if(std::chrono::steady_clock::now()>=end)return;std::this_thread::yield();}
        }
    });
    for(auto& t:threads)t.join();
    CHECK(concurrent->snapshot().size()==producers*each);
    auto accepted=concurrent->snapshot();
    CHECK(std::unordered_set<uint64_t>(accepted.begin(),accepted.end()).size()==accepted.size());
    live->close();
    CHECK(!send({10001}));
    auto oldTouches=concurrent->callbackTouches.load();
    bool refusedAll=true;
    for(int i=0;i<1000;++i)refusedAll &= !send({uint64_t(i)});
    CHECK(refusedAll);
    CHECK(concurrent->callbackTouches.load()==oldTouches);
    concurrent->drain();
    live->publish(1);
    CHECK(send({10002}));
    CHECK(concurrent->snapshot().size()==1);
    auto raceQueue=std::make_shared<MockPrepQueue>();
    raceQueue->cap=80000;
    auto raceGate=Bridge::bind(raceQueue);
    auto raceCallback=Bridge::callback(raceGate);
    raceGate->publish(80000);
    std::atomic<bool> finish{false};
    threads.clear();
    for(int i=0;i<4;++i)threads.emplace_back([&,i]{
        uint64_t serial=uint64_t(i)<<32;
        while(!finish.load(std::memory_order_acquire))raceCallback({++serial});
    });
    for(int i=0;i<500;++i)raceGate->publish(i%3!=0 ? 4 : 0);
    raceGate->close();
    finish.store(true,std::memory_order_release);
    for(auto& t:threads)t.join();
    raceQueue->stop();
    CHECK(!raceCallback({20001}));
    raceGate.reset();raceQueue.reset();
    CHECK(!raceCallback({20002}));
    // Unconsumed credits must expire even when the graphics owner stops pumping.
    auto stalledQueue=std::make_shared<MockPrepQueue>();
    auto stalledGate=Bridge::bind(stalledQueue);
    auto stalledCallback=Bridge::callback(stalledGate);
    stalledGate->publish(3);
    CHECK(stalledCallback({30001}));
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    const auto stalledTouches=stalledQueue->callbackTouches.load();
    unsigned staleAccepted=0;
    for(unsigned i=0;i<1000;++i)staleAccepted += stalledCallback({40000+i});
    std::cout << "stale_admissions=" << staleAccepted << '\n';
    CHECK(staleAccepted==0);
    CHECK(stalledQueue->callbackTouches.load()==stalledTouches);
    CHECK(!stalledGate->open() && stalledGate->remaining()==0);
    stalledGate->publish(2);
    CHECK(stalledCallback({30002}) && stalledCallback({30003}) && !stalledCallback({30004}));
    auto lockQueue=std::make_shared<MockPrepQueue>();
    auto lockGate=Bridge::bind(lockQueue);lockGate->publish(2);
    auto lockCallback=Bridge::callback(lockGate);
    std::unique_lock held(lockGate->mutex_);
    std::promise<void> started;auto entered=started.get_future();
    auto blocked=std::async(std::launch::async,[&]{started.set_value();const auto begin=std::chrono::steady_clock::now();const bool accepted=lockCallback({50001});return std::pair{accepted,std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count()};});
    entered.wait();const bool immediate=blocked.wait_for(std::chrono::milliseconds(150))==std::future_status::ready;
    held.unlock();const auto [acceptedWhileHeld,offerUs]=blocked.get();
    std::cout<<"contended_gate_offer_us="<<offerUs<<" immediate="<<immediate<<" accepted="<<acceptedWhileHeld<<'\n';
    CHECK(immediate && !acceptedWhileHeld);
    CHECK(lockGate->remaining()==2 && lockQueue->snapshot().empty());
    CHECK(lockCallback({50002}));
    if(bench){
        auto q=std::make_shared<MockPrepQueue>();q->cap=500000;
        auto g=Bridge::bind(q);g->publish(200000);auto f=Bridge::callback(g);
        const auto t1=std::chrono::steady_clock::now();
        for(uint64_t i=0;i<200000;++i)f({i});
        const auto t2=std::chrono::steady_clock::now();
        std::cout<<"bridge_200000_us="<<std::chrono::duration_cast<std::chrono::microseconds>(t2-t1).count()<<'\n';
    }
    std::cout << "PASS " << checks << "/" << checks << "\n";
    return 0;
}
