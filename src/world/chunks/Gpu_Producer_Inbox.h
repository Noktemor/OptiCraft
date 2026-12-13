#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace OptiCraft {
// One control-plane slot per world. The graphics owner can offer or revoke
// a session; only the world owner installs it into the streaming policy.
// Revocation is scoped to the exact session, never to a replacement.
template<class Producer>
class Gpu_Producer_Inbox final {
public:
    class Session final {
        const Producer producer_;
        std::atomic<bool> stopped_{false};
    public:
        explicit Session(Producer producer):producer_(std::move(producer)){}
        void stop() noexcept { stopped_.store(true,std::memory_order_release); }
        bool stopped() const noexcept { return stopped_.load(std::memory_order_acquire); }
        template<class Request> bool offer(const Request& r) const {
            return !stopped() && producer_(r);
        }
    };
    using Handle=std::shared_ptr<Session>;
    struct Update { Handle session; bool stopped=false; };

    // Allocate before taking the lock. No queue growth or renderer callback
    // under the mutex. Failure leaves the old session untouched.
    Handle submit(Producer producer) {
        if(!producer)return {};
        auto session=std::make_shared<Session>(std::move(producer));
        std::lock_guard lock(mutex_);
        if(closed_ || current_)return {};
        current_=session;
        return session;
    }
    // World owner only. Closing seals the inbox for the rest of this manager's
    // lifetime (Game constructs a new manager for the next world).
    Update poll(bool closing=false) {
        std::lock_guard lock(mutex_);
        if(closing){
            closed_=true;
            if(current_)current_->stop();
        }
        if(current_ && current_->stopped()){
            current_.reset();
            return {{},true};
        }
        return {current_,closed_};
    }
private:
    std::mutex mutex_;
    Handle current_;
    bool closed_=false;
};
}
