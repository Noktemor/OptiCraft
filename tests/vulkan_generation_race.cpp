#include "rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <thread>
using namespace OptiCraft::Vulkan;
namespace OptiCraft::Vulkan {
size_t ChunkKeyHash::operator()(const ChunkKey& k) const noexcept {return size_t(uint32_t(k.x)) ^ (size_t(uint32_t(k.dimension))<<32);}
}
struct BlockingFeed {
    std::mutex mutex;
    std::condition_variable cv;
    bool inside = false;
    bool released = false;
    int unloads=0;
    int resets=0;
    void chunkUnloaded(ChunkKey) {
        std::unique_lock lock(mutex);
        inside=true;cv.notify_all();
        cv.wait(lock,[&]{return released;});
        ++unloads;
    }
    void clear(){++resets;}
};
int main(){
    VulkanFeedLifecycleInbox inbox;
    BlockingFeed feed;
    inbox.chunkUnloaded({0,5,0,0});
    std::thread graphics([&]{drainVulkanFeedLifecycle(inbox,feed);});
    {
        std::unique_lock lock(feed.mutex);
        if(!feed.cv.wait_for(lock,std::chrono::seconds(2),[&]{return feed.inside;})){
            std::cerr<<"FAIL graphics callback never started\n";graphics.detach();return 1;
        }
    }
    std::atomic<bool> started=false,done=false;
    std::thread producer([&]{started=true;inbox.resetWorld();done=true;});
    while(!started.load())std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    const bool blocked=!done.load();
    {
        std::lock_guard lock(feed.mutex);feed.released=true;
    }
    feed.cv.notify_all();
    graphics.join();producer.join();
    const auto newGeneration=inbox.generation();
    const bool staleAccepted=inbox.chunkUnloaded({0,5,0,0},newGeneration-1);
    const auto reset=inbox.take();
    const bool freshAccepted=inbox.chunkUnloaded({0,6,0,0},newGeneration);
    const auto fresh=inbox.take();
    const bool isolated=!staleAccepted && freshAccepted && fresh.unloaded.size()==1 && fresh.unloaded[0].x==6;
    bool ok=blocked && done && feed.unloads==1 && reset.reset && isolated;
    std::cout<<(blocked?"PASS":"FAIL")<<" resetWorld waits for in-flight GPU unload\n";
    std::cout<<(feed.unloads==1?"PASS":"FAIL")<<" in-flight unload completed\n";
    std::cout<<(done?"PASS":"FAIL")<<" generation advances after barrier\n";
    std::cout<<(reset.reset?"PASS":"FAIL")<<" reset delivered exactly once\n";
    std::cout<<(!staleAccepted?"PASS":"FAIL")<<" old-world notification rejected after reset\n";
    std::cout<<(freshAccepted?"PASS":"FAIL")<<" current-world notification accepted\n";
    std::cout<<(isolated?"PASS":"FAIL")<<" old and current world keys kept isolated\n";
    return ok?0:1;
}
