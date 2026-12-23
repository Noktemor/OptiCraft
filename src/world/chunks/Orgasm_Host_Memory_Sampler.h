#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

// A single low-frequency reader publishes a coherent pair. The owner never
// acquires its mutex, waits for /proc/cgroup IO, or joins between frames.
// Sequentially consistent atomics keep the seqlock pair coherent on all CPUs.
class Host_Memory_Sampler {
public:
    struct Sample {
        uint64_t total=0,available=0;
        std::chrono::steady_clock::time_point published{};
        bool valid() const noexcept {return total&&available<=total;}
    };
    using Reader=std::function<Sample()>;
    explicit Host_Memory_Sampler(Reader reader,
            std::chrono::milliseconds period=std::chrono::seconds(1))
        :reader_(std::move(reader)),period_(period),worker_([this]{run();}){}
    Host_Memory_Sampler(const Host_Memory_Sampler&)=delete;
    Host_Memory_Sampler& operator=(const Host_Memory_Sampler&)=delete;
    ~Host_Memory_Sampler(){
        {std::lock_guard lock(wait_mutex_);stop_=true;}
        wait_cv_.notify_one();worker_.join();
    }
    std::optional<Sample> latest(uint64_t* observed=nullptr)const noexcept{
        const auto before=sequence_.load();
        if(!before||(before&1u))return {};
        const auto stamp=std::chrono::steady_clock::time_point(
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::nanoseconds(published_ns_.load())));
        Sample value{total_.load(),available_.load(),stamp};
        if(sequence_.load()!=before)return {};
        if(observed)*observed=before;
        return value;
    }
    std::optional<Sample> poll(uint64_t& consumed)const noexcept{
        uint64_t observed=0;auto value=latest(&observed);
        if(!value||observed==consumed)return {};
        consumed=observed;
        // Invalid observations still advance the sequence but do not
        // override the previously known pressure or create new credits.
        return value;
    }
private:
    void run()noexcept{
        uint64_t sequence=0;
        while(true){
            Sample s{};
            try{s=reader_();}catch(...){}
            sequence_.store(++sequence);
            total_.store(s.total);available_.store(s.available);
            published_ns_.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
            sequence_.store(++sequence);
            std::unique_lock lock(wait_mutex_);
            if(wait_cv_.wait_for(lock,period_,[&]{return stop_;}))return;
        }
    }
    Reader reader_;
    std::chrono::milliseconds period_;
    std::atomic<uint64_t> sequence_{0},total_{0},available_{0};
    std::atomic<int64_t> published_ns_{0};
    std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    bool stop_=false;
    std::thread worker_; // declared last: constructor cannot race uninitialized state
};
