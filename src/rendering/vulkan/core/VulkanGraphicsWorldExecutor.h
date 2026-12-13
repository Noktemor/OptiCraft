#pragma once

#include <list>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace OptiCraft::Vulkan {

// Render-thread-only execution barrier for world attach/detach and GPU teardown.
// The caller may own Chunk_Manager references; invokeSync() does not return
// until the render owner has finished the callback, so those references cannot
// be destroyed while attach/detach is still executing.
//
// IMPORTANT: this is a rare world-transition rendezvous, not a general-purpose
// render job queue. The render loop must call pump() even when no frame is ready.
// It does NOT make OwnedWorldRuntime's live Chunk_Manager access thread-safe.
class VulkanGraphicsWorldExecutor final {
public:
    VulkanGraphicsWorldExecutor()=default;
    VulkanGraphicsWorldExecutor(const VulkanGraphicsWorldExecutor&)=delete;
    VulkanGraphicsWorldExecutor& operator=(const VulkanGraphicsWorldExecutor&)=delete;
    ~VulkanGraphicsWorldExecutor(){stop();}

    void bindOwner(){
        std::lock_guard lock(mutex_);
        if(stopped_)throw std::logic_error("Vulkan graphics world executor is stopped");
        const auto current=std::this_thread::get_id();
        if(owner_!=std::thread::id{} && owner_!=current)
            throw std::logic_error("Vulkan graphics world owner changed");
        owner_=current;
    }

    // Game lifecycle operations already run on the frontend after parking the
    // world. Refuse an accidental call from a simulation callback rather than
    // letting it block waiting for a frame/pump. No remote request is enqueued.
    void invokeOwner(std::function<void()> task){
        {
            std::lock_guard lock(mutex_);
            if(stopped_ || owner_!=std::this_thread::get_id())
                throw std::logic_error("Vulkan world lifecycle requires graphics owner");
        }
        invokeSync(std::move(task));
    }

    void invokeSync(std::function<void()> task){
        if(!task)throw std::invalid_argument("Empty Vulkan world transition");
        std::future<void> result;
        bool onOwner=false;
        {
            std::lock_guard lock(mutex_);
            if(stopped_)throw std::logic_error("Vulkan graphics world executor is stopped");
            if(owner_==std::thread::id{})throw std::logic_error("Vulkan graphics owner not bound");
            onOwner=(owner_==std::this_thread::get_id());
            if(!onOwner){
                auto request=std::make_shared<Request>();
                request->action=std::move(task);
                result=request->completed.get_future();
                queue_.push_back(std::move(request));
            }
        }
        if(onOwner){
            std::lock_guard executionLock(executionMutex_);
            // Drain only at the outermost operation. Nested owner callbacks
            // are part of the current transaction, not a new FIFO boundary.
            if (!executing_) pump();
            {
                // stop() may have won the execution barrier before us, or
                // a queued callback may have stopped the executor in pump().
                std::lock_guard lock(mutex_);
                if(stopped_)throw std::logic_error("Vulkan graphics world executor is stopped");
            }
            ExecutionScope scope(executing_);
            task();
        }else result.get(); // wait WITHOUT holding the queue mutex
    }

    // Must be invoked ONLY by the graphics owner, including paused/menu frames.
    void pump(){
        std::lock_guard executionLock(executionMutex_);
        {
            std::lock_guard lock(mutex_);
            if(owner_!=std::this_thread::get_id())
                throw std::logic_error("Vulkan graphics world pumped off owner thread");
        }
        // A callback may call invokeSync() or pump() itself. Do not execute
        // unrelated queued world transitions inside an unfinished operation.
        if(executing_)return;
        // Work arriving while pumping is left for the next owner iteration.
        // A continuous producer cannot monopolize the render/teardown loop.
        std::size_t remaining;
        {
            std::lock_guard lock(mutex_);
            remaining=queue_.size();
        }
        while(remaining--){
            std::shared_ptr<Request> request;
            {
                std::lock_guard lock(mutex_);
                if(stopped_ || queue_.empty())return;
                request=std::move(queue_.front());queue_.pop_front();
            }
            try {
                ExecutionScope scope(executing_);
                request->action();
                request->completed.set_value();
            }catch(...){request->completed.set_exception(std::current_exception());}
        }
    }

    void stop() noexcept {
        // Close admission immediately, even if a callback is inside the
        // execution barrier. Never hold the queue lock while waiting for GPU
        // ownership. List splice does not allocate during noexcept shutdown.
        std::list<std::shared_ptr<Request>> abandoned;
        {
            std::lock_guard lock(mutex_);
            stopped_=true;
            abandoned.splice(abandoned.end(),queue_);
        }
        for(auto& request:abandoned){
            try {request->completed.set_exception(std::make_exception_ptr(
                std::runtime_error("Vulkan graphics owner stopped before world transition")));}
            catch(...){}
        }
        // A promise whose explicit completion failed is broken on destruction.
        // Release queued callers BEFORE waiting on the executing operation.
        abandoned.clear();
        // Even concurrent/repeated stop callers must wait for the in-flight
        // callback. A stop from that callback itself can only close admission.
        std::lock_guard executionLock(executionMutex_);
    }

private:
    struct ExecutionScope {
        bool& active;
        const bool previous;
        explicit ExecutionScope(bool& flag) noexcept : active(flag),previous(flag) {active=true;}
        ~ExecutionScope(){active=previous;}
    };
    struct Request {
        std::function<void()> action;
        std::promise<void> completed;
    };
    // Recursive only to allow a graphics-owner transition to invoke another
    // transition (or stop) without releasing the world-lifetime barrier.
    std::recursive_mutex executionMutex_;
    mutable std::mutex mutex_;
    std::thread::id owner_{};
    bool stopped_=false;
    bool executing_=false; // executionMutex_ only
    std::list<std::shared_ptr<Request>> queue_;
};
// One bounded Vulkan driver lane. From submit() until tryFinish() observes
// completion, the frontend cannot read or mutate the borrowed backend. The
// frontend is free to route input through independent simulation inboxes.
class VulkanFrameSubmissionWorker final {
public:
    VulkanFrameSubmissionWorker() : frontend_(std::this_thread::get_id()) {
        thread_=std::thread([this]{run();});
    }
    VulkanFrameSubmissionWorker(const VulkanFrameSubmissionWorker&)=delete;
    VulkanFrameSubmissionWorker& operator=(const VulkanFrameSubmissionWorker&)=delete;
    ~VulkanFrameSubmissionWorker(){
        {std::lock_guard lock(mutex_); stopping_=true;}
        cv_.notify_all();
        if(thread_.joinable())thread_.join();
    }

    [[nodiscard]] std::thread::id driverId() const noexcept { return thread_.get_id(); }

    void submit(std::function<void()> action){
        requireFrontend();
        if(!action)throw std::invalid_argument("Empty frame submission");
        std::lock_guard lock(mutex_);
        if(active_ || stopping_)throw std::logic_error("Frame submission already active or stopped");
        action_=std::move(action);
        active_=true;
        pending_=true;
        cv_.notify_one();
    }

    // No queue and no wait: even a completed job retains the frontend's
    // ownership barrier until its result (including exceptions) is observed.
    [[nodiscard]] bool tryFinish(){
        requireFrontend();
        std::exception_ptr error;
        {
            std::lock_guard lock(mutex_);
            if(pending_)return false;
            active_=false;
            error=std::exchange(error_,{});
        }
        if(error)std::rethrow_exception(error);
        return true;
    }

    // Short idle wait only: wake immediately on completion, but preserve the
    // frontend's event cadence if a driver call has stalled.
    void waitForProgress(std::chrono::milliseconds limit) {
        requireFrontend();
        std::unique_lock lock(mutex_);
        cv_.wait_for(lock,limit,[this]{return !pending_;});
    }

    template<class Pump>
    void execute(std::function<void()> action,Pump&& pump){
        using namespace std::chrono_literals;
        submit(std::move(action));
        std::exception_ptr eventError;
        for (;;) {
            {
                std::unique_lock lock(mutex_);
                if (cv_.wait_for(lock,4ms,[this]{return !pending_;})) break;
            }
            if(!eventError)
                try{pump();}catch(...){eventError=std::current_exception();}
        }
        (void)tryFinish(); // observes worker errors before event-pump errors
        if(eventError)std::rethrow_exception(eventError);
    }
private:
    void requireFrontend()const {
        if(std::this_thread::get_id()!=frontend_)
            throw std::logic_error("Frame submission requires the frontend owner");
    }

    void run(){
        std::unique_lock lock(mutex_);
        for(;;){
            cv_.wait(lock,[this]{return stopping_ || pending_;});
            if(!pending_ && stopping_)return;
            auto action=std::move(action_);
            lock.unlock();
            std::exception_ptr error;
            try{action();}catch(...){error=std::current_exception();}
            action={}; // release frame captures before handing back ownership
            lock.lock();
            error_=std::move(error); pending_=false;
            cv_.notify_all();
        }
    }
    const std::thread::id frontend_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::function<void()> action_;
    std::exception_ptr error_;
    bool pending_=false,active_=false,stopping_=false;
    std::thread thread_;
};

} // namespace OptiCraft::Vulkan
