#pragma once
#include <condition_variable>
#include <future>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

// One reusable background worker, one queued move-owned task. The lifecycle
// owner serializes each job with its future. Publication takes immutable data;
// a separate capture lane may borrow the parked world until acknowledgement.
// Call stop before releasing resources referenced by any accepted job.
class Checkpoint_Publication_Lane {
    std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<std::packaged_task<bool()>> queued_;
    std::thread worker_;
    bool stop_=false;
    void run() noexcept {
        for(;;){
            std::packaged_task<bool()> task;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock,[&]{return stop_||queued_.has_value();});
                if(!queued_)return;
                task=std::move(*queued_);
                queued_.reset();
            }
            try{task();}catch(...){/* packaged_task future carries callable failure */}
        }
    }
public:
    Checkpoint_Publication_Lane()=default;
    Checkpoint_Publication_Lane(const Checkpoint_Publication_Lane&)=delete;
    Checkpoint_Publication_Lane& operator=(const Checkpoint_Publication_Lane&)=delete;
    ~Checkpoint_Publication_Lane(){stop();}
    bool available()const noexcept{return worker_.joinable();} // owner only
    bool start() noexcept {
        if(available())return true;
        try{
            std::lock_guard lock(mutex_);
            stop_=false;
            worker_=std::thread([this]{run();});
            return true;
        }catch(...){return false;}
    }
    template<class F>
    std::future<bool> submit(F&& fn){
        std::packaged_task<bool()> task(std::forward<F>(fn));
        auto result=task.get_future();
        {
            std::lock_guard lock(mutex_);
            if(!available()||stop_||queued_)throw std::logic_error("checkpoint publication lane unavailable");
            queued_.emplace(std::move(task));
        }
        cv_.notify_one();
        return result;
    }
    void stop() noexcept {
        if(!available())return;
        {
            std::lock_guard lock(mutex_);
            stop_=true;
        }
        cv_.notify_one();
        worker_.join(); // if a task is accepted it completes; no destructive cancel
    }
};
