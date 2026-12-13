#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include "core/game/Presented_Frame_Input.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
#include <tuple>

using OptiCraft::Vulkan::VulkanGraphicsWorldExecutor;
static int passed=0,total=0;
static void check(const char* message,bool condition){
    ++total;passed+=condition?1:0;
    std::cout<<(condition?"PASS ":"FAIL ")<<message<<'\n';
}
template<class F> static void until(F&& done,VulkanGraphicsWorldExecutor& executor){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(!done() && std::chrono::steady_clock::now()<deadline){
        executor.pump();std::this_thread::yield();
    }
    executor.pump();
}
int main(){
    const auto owner=std::this_thread::get_id();
    {
        VulkanGraphicsWorldExecutor gate;
        bool threw=false;
        try{gate.invokeSync([]{});}catch(const std::logic_error&){threw=true;}
        check("unbound owner rejects GPU transitions",threw);
        gate.bindOwner();gate.bindOwner();
        check("owner bind idempotent",true);
        int value=0;
        gate.invokeSync([&]{++value;});
        check("graphics owner executes synchronously",value==1);
        std::atomic<bool> running=false,completed=false;
        std::atomic<bool> onOwner=false;
        std::thread other([&]{
            running=true;
            gate.invokeSync([&]{onOwner=(std::this_thread::get_id()==owner);++value;});
            completed=true;
        });
        while(!running)std::this_thread::yield();
        // No pump yet: a producer must NOT touch Vulkan state itself.
        std::this_thread::sleep_for(std::chrono::milliseconds(7));
        check("remote producer cannot execute GPU work",value==1&&!completed);
        until([&]{return completed.load();},gate);
        other.join();
        check("remote transition executed on graphics owner",completed&&onOwner&&value==2);
        std::atomic<bool> rejected=false,done=false;
        std::thread err([&]{
            try{gate.invokeSync([]{throw std::runtime_error("GPU transition failed");});}
            catch(const std::runtime_error&){rejected=true;}
            done=true;
        });
        until([&]{return done.load();},gate);err.join();
        check("graphics callback errors propagated to requester",rejected);
        gate.invokeSync([&]{++value;});
        check("dispatcher survives failed callback",value==3);
        constexpr int producers=4,perProducer=180;
        std::atomic<int> count=0,finished=0;
        std::atomic<bool> wrongThread=false;
        std::vector<std::thread> threads;
        for(int p=0;p<producers;++p)threads.emplace_back([&]{
            for(int i=0;i<perProducer;++i)
                gate.invokeSync([&]{
                    if(std::this_thread::get_id()!=owner)wrongThread=true;
                    ++count;
                });
            ++finished;
        });
        until([&]{return finished==producers;},gate);
        for(auto& t:threads)t.join();
        check("concurrent senders execute every transition once",count==producers*perProducer);
        check("all concurrent callbacks run on graphics thread",!wrongThread);
        std::atomic<bool> started=false,offThreadRejected=false;
        std::thread invalid([&]{
            try{gate.pump();}catch(const std::logic_error&){offThreadRejected=true;}
            started=true;
        });
        invalid.join();
        check("pump refuses wrong thread",started&&offThreadRejected);
        std::atomic<bool> wrongBindRejected=false;
        std::thread badBind([&]{
            try{gate.bindOwner();}catch(const std::logic_error&){wrongBindRejected=true;}
        });badBind.join();
        check("owner cannot silently migrate",wrongBindRejected);
    }
    {
        VulkanGraphicsWorldExecutor gate;gate.bindOwner();
        std::atomic<bool> waiting=false,rejected=false,finished=false;
        std::thread producer([&]{
            waiting=true;
            try{gate.invokeSync([]{throw std::runtime_error("should not execute");});}
            catch(const std::runtime_error&){rejected=true;}
            finished=true;
        });
        while(!waiting)std::this_thread::yield();
        // stop cancels queued world references before the Game is destroyed.
        std::this_thread::sleep_for(std::chrono::milliseconds(7));
        gate.stop();producer.join();
        check("shutdown cancels blocked world transitions",rejected&&finished);
        bool stopped=false;
        try{gate.invokeSync([]{});}catch(const std::logic_error&){stopped=true;}
        check("no callbacks can enqueue after shutdown",stopped);
        gate.stop();
        check("repeated shutdown is harmless",true);
    }
    {
        // The graphics owner runs on a dedicated thread to model the future
        // independent simulation. stop() on another thread must not overtake
        // a world-detach callback that already started.
        VulkanGraphicsWorldExecutor gate;
        std::atomic<bool> ready=false,loop=true,inside=false,release=false;
        std::atomic<bool> requesterDone=false,stopStarted=false,stopDone=false;
        std::thread graphics([&]{
            gate.bindOwner();ready=true;
            while(loop){gate.pump();std::this_thread::yield();}
        });
        while(!ready)std::this_thread::yield();
        std::thread requester([&]{
            gate.invokeSync([&]{
                inside=true;
                while(!release)std::this_thread::yield();
            });
            requesterDone=true;
        });
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(!inside && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
        check("cross-thread world detach starts on graphics owner",inside);
        std::thread stopper([&]{stopStarted=true;gate.stop();stopDone=true;});
        while(!stopStarted)std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        check("shutdown waits for in-flight GPU world callback",!stopDone);
        release=true;
        requester.join();stopper.join();loop=false;graphics.join();
        check("shutdown and callback finish without dangling world",stopDone&&requesterDone);
    }
    {
        // A second producer arrives while the first owner operation is active.
        // A nested invokeSync must not run that producer inside the first operation.
        VulkanGraphicsWorldExecutor gate; gate.bindOwner();
        std::atomic<bool> posting=false, done=false;
        std::vector<int> order;
        std::thread other;
        gate.invokeSync([&]{
            order.push_back(1);
            other=std::thread([&]{posting=true;gate.invokeSync([&]{order.push_back(4);});done=true;});
            while(!posting)std::this_thread::yield();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            gate.invokeSync([&]{order.push_back(2);});
            gate.pump(); // nested explicit pump is also not a dispatch boundary
            order.push_back(3);
        });
        check("nested owner operation cannot interleave another transition",order==std::vector<int>{1,2,3});
        until([&]{return done.load();},gate);other.join();
        check("queued transition executes after outer operation",order==std::vector<int>{1,2,3,4});
    }
    {
        // Keep the actual owner callback blocked while shutdown runs. A new
        // request must be rejected/cancelled immediately, not when the GPU returns.
        VulkanGraphicsWorldExecutor gate;
        std::atomic<bool> ready=false,loop=true,inside=false,release=false;
        std::atomic<bool> stopStarted=false,stopDone=false,lateDone=false,lateRan=false;
        std::thread graphics([&]{gate.bindOwner();ready=true;while(loop){gate.pump();std::this_thread::yield();}});
        while(!ready)std::this_thread::yield();
        std::thread first([&]{gate.invokeSync([&]{inside=true;while(!release)std::this_thread::yield();});});
        while(!inside)std::this_thread::yield();
        std::thread stopper([&]{stopStarted=true;gate.stop();stopDone=true;});
        while(!stopStarted)std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        auto begin=std::chrono::steady_clock::now();
        std::thread late([&]{try{gate.invokeSync([&]{lateRan=true;});}catch(const std::exception&){}lateDone=true;});
        auto deadline=begin+std::chrono::milliseconds(150);
        while(!lateDone&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        std::cout<<"STOP_ADMISSION milliseconds="<<elapsed<<" completed="<<lateDone.load()<<'\n';
        check("stop closes admission before current GPU work completes",lateDone&&!lateRan);
        check("stop still waits for active callback",!stopDone);
        release=true;first.join();stopper.join();late.join();loop=false;graphics.join();
        check("late GPU operation never executed",!lateRan&&stopDone&&lateDone);
    }
    {
        // A pump has a finite entry batch. New arrivals during a callback
        // must not extend the current batch indefinitely.
        VulkanGraphicsWorldExecutor gate;gate.bindOwner();
        std::atomic<bool> firstPosting=false,secondPosting=false,secondDone=false;
        bool firstRan=false,secondRan=false;std::thread second;
        std::thread first([&]{firstPosting=true;gate.invokeSync([&]{
            firstRan=true;
            second=std::thread([&]{secondPosting=true;gate.invokeSync([&]{secondRan=true;});secondDone=true;});
            while(!secondPosting)std::this_thread::yield();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        });});
        while(!firstPosting)std::this_thread::yield();
        while(!firstRan){gate.pump();std::this_thread::yield();}
        check("new arrivals cannot extend active pump batch",!secondRan);
        until([&]{return secondDone.load();},gate);first.join();second.join();
        check("deferred arrivals complete on next pump",secondRan&&secondDone);
    }
    {
        // Production Game lifecycle path: a simulation thread must never wait
        // for a graphics frame to perform an accidental attach/detach request.
        VulkanGraphicsWorldExecutor gate;
        bool unbound=false;
        try{gate.invokeOwner([]{});}catch(const std::logic_error&){unbound=true;}
        check("owner-only route rejects unbound executor",unbound);
        gate.bindOwner();
        int callbacks=0;
        gate.invokeOwner([&]{++callbacks;});
        check("owner-only lifecycle executes once",callbacks==1);
        std::atomic<bool> rejected=false,done=false;
        std::atomic<int> remoteCallbacks=0;
        std::thread worker([&]{try{gate.invokeOwner([&]{++remoteCallbacks;});}
            catch(const std::logic_error&){rejected=true;}done=true;});
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
        // No graphics pumping until the test observes the return.
        while(!done && std::chrono::steady_clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check("remote lifecycle rejected without graphics pump",done&&rejected);
        gate.pump();worker.join();
        check("rejected lifecycle never enqueues a callback",remoteCallbacks==0);
        gate.stop();
        bool stopped=false;
        try{gate.invokeOwner([]{});}catch(const std::logic_error&){stopped=true;}
        check("owner-only lifecycle rejected after stop",stopped);
    }
    {
        // One controlled driver stall. The old inline path cannot deliver
        // frontend events during that stall; the new path must do so.
        using namespace std::chrono_literals;
        auto run_stall=[&](auto&& dispatch){
            const auto start=std::chrono::steady_clock::now();
            auto first=std::chrono::steady_clock::time_point{};
            int polls=0;
            std::thread::id driver;
            dispatch([&]{driver=std::this_thread::get_id();std::this_thread::sleep_for(150ms);},[&]{
                if(!polls)first=std::chrono::steady_clock::now();
                ++polls;
                if(std::this_thread::get_id()!=owner)throw std::logic_error("poll on wrong thread");
            });
            const auto end=std::chrono::steady_clock::now();
            return std::tuple{polls,std::chrono::duration<double,std::milli>((polls?first:end)-start).count(),driver};
        };
        auto [oldPolls,oldMs,oldDriver]=run_stall([](auto&& action,auto&&){action();});
        OptiCraft::Vulkan::VulkanFrameSubmissionWorker worker;
        auto [newPolls,newMs,newDriver]=run_stall([&](auto&& action,auto&& pump){worker.execute(action,pump);});
        std::cout<<"FRAME_DRIVER_STALL inline="<<oldMs<<"ms polls="<<oldPolls
                 <<" worker="<<newMs<<"ms polls="<<newPolls<<'\n';
        check("driver stall still allows frontend event pump",oldPolls==0&&newPolls>0&&newMs<oldMs);
        check("driver runs on persistent separate worker",oldDriver==owner&&newDriver!=owner);
        bool same=true;int completed=0;
        for(int i=0;i<2000;++i)worker.execute([&]{same&=std::this_thread::get_id()==newDriver;++completed;},[]{});
        check("bounded rendezvous completes every job on same worker",same&&completed==2000);
        bool rejected=false;
        std::thread other([&]{try{worker.execute([]{},[]{});}catch(const std::logic_error&){rejected=true;}});other.join();
        check("non-frontend producer cannot lend backend",rejected);
        bool nested=false;
        worker.execute([]{std::this_thread::sleep_for(30ms);},[&]{
            try{worker.execute([]{},[]{});}catch(const std::logic_error&){nested=true;}
        });
        check("nested submission while event pump is active rejected",nested);
        bool driverFailed=false;
        try{worker.execute([]{throw std::runtime_error("driver failure");},[]{});}catch(const std::runtime_error&){driverFailed=true;}
        check("driver exception propagates to frontend",driverFailed);
        std::atomic<bool> released=false;
        bool eventFailed=false;
        try{worker.execute([&]{std::this_thread::sleep_for(40ms);released=true;},[]{throw std::runtime_error("window failure");});}
        catch(const std::runtime_error&){eventFailed=true;}
        check("event failure drains in-flight job before unwind",eventFailed&&released);
        auto capture=std::make_shared<int>(7);std::weak_ptr<int> weak=capture;
        worker.execute([c=std::move(capture)]{},[]{});
        check("frame captures destroyed before acknowledgement",weak.expired());
        worker.execute([&]{++completed;},[]{});
        check("worker reusable after exception",completed==2001);
    }
    {
        using namespace std::chrono_literals;
        OptiCraft::Vulkan::VulkanFrameSubmissionWorker lane;
        std::promise<void> release;
        auto latch=release.get_future();
        std::atomic<bool> entered=false;
        lane.submit([&]{entered=true;latch.wait();throw std::runtime_error("late driver failure");});
        const auto deadline=std::chrono::steady_clock::now()+1s;
        while(!entered && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
        check("async result polling does not wait for a blocked driver",entered&&!lane.tryFinish());
        bool rejected=false;
        try{lane.submit([]{});}catch(const std::logic_error&){rejected=true;}
        check("single in-flight frame rejects a second submit",rejected);
        release.set_value();
        lane.waitForProgress(1s);
        bool failed=false;
        try{(void)lane.tryFinish();}catch(const std::runtime_error&){failed=true;}
        check("async driver exception returns to frontend exactly once",failed&&lane.tryFinish());
    }
    {
        struct Hit {int width=0,session=0;};
        Presented_Frame_Input<Hit> frames;
        frames.begin();frames.draft()={960,4};frames.finish(true);
        frames.begin();frames.draft()={1200,5};
        check("prepared layout cannot replace shown hit targets",frames.shown().width==960&&frames.shown().session==4);
        frames.finish(false);
        check("skipped presentation keeps old layout and session",frames.shown().width==960&&frames.shown().session==4);
        frames.begin();frames.draft()={1200,6};frames.finish(true);
        check("accepted presentation commits dimensions and session together",frames.shown().width==1200&&frames.shown().session==6);
        frames.invalidate();
        check("world or backend change invalidates input targets",frames.shown().session==0&&frames.draft().session==0);
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
