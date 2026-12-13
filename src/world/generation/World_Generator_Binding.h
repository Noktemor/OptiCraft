#pragma once
#include <atomic>
#include <memory>
#include <stdexcept>
#include <utility>

// A manager belongs to exactly one configured world. The owner binds once,
// before admitting work; readers may observe null until release publication.
// The strong reference is never replaced, so ordinary lookups do not take a
// lock or increment a reference count. A lease can outlive the manager.
namespace OptiCraft {
template<class Generator>
class World_Generator_Binding {
    std::shared_ptr<const Generator> owner_;
    std::atomic<const Generator*> published_{nullptr};
public:
    void bind(std::shared_ptr<const Generator> generator) {
        if (!generator || owner_) throw std::logic_error("World generator must be bound once per manager");
        owner_=std::move(generator);
        published_.store(owner_.get(),std::memory_order_release);
    }
    const Generator* get() const noexcept {
        return published_.load(std::memory_order_acquire);
    }
    std::shared_ptr<const Generator> lease() const noexcept {
        if (!get()) return {};
        return owner_; // immutable after publication
    }
};
}
