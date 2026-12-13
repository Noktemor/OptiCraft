#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
using OptiCraft::Vulkan::VulkanGraphicsWorldExecutor;
int main(){
    int verified=0,passed=0;
    // Count only trials in which the queued callback actually ran during pump().
    for(int i=0;i<30 && verified<10;++i){
        VulkanGraphicsWorldExecutor gate;gate.bindOwner();
        std::atomic<bool> started=false;bool pumped=false,ownerRan=false,rejected=false;
        std::thread other([&]{started=true;try{gate.invokeSync([&]{pumped=true;gate.stop();});}catch(...) {}});
        while(!started)std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        try{gate.invokeSync([&]{ownerRan=true;});}catch(const std::logic_error&){rejected=true;}
        if(pumped){++verified;if(!ownerRan&&rejected)++passed;}
        gate.stop();other.join();
    }
    std::cout<<"FIFO stop recheck: "<<passed<<'/'<<verified<<" (10 verified trials required)\n";
    return verified!=10||passed!=verified;
}
