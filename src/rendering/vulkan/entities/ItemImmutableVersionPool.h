#pragma once
#include <array>
#include <memory>
#include <vector>
#include <stdexcept>
#include <cstdint>
#include <algorithm>
namespace OptiCraft::Vulkan {
// Owner-thread pool. A bound frame-slot reference is released only after
// that slot's fence. An idle entry has precisely the pool's own reference,
// so writers cannot overwrite a buffer referenced by an in-flight frame.
template<class T,size_t Frames> class ItemImmutableVersionPool {
    std::vector<std::shared_ptr<T>> entries_;
    std::shared_ptr<T> current_;
    std::array<std::shared_ptr<T>,Frames> bound_{};
public:
    const T* bound(size_t slot)const noexcept{return bound_[slot].get();}
    const T* current()const noexcept{return current_.get();}
    const T* findRevision(uint64_t revision)const noexcept{
        for(const auto& v:entries_)if(v->revision==revision)return v.get();
        return nullptr;
    }
    // Read-only reactivation of a still-resident version. Bound slots
    // retain their own shared reference until their fences complete.
    bool activateRevision(uint64_t revision)noexcept{
        for(const auto& v:entries_)if(v->revision==revision){current_=v;return true;}
        return false;
    }
    size_t size()const noexcept{return entries_.size();}
    void release(size_t slot)noexcept{bound_[slot].reset();}
    bool bindCurrent(size_t slot,uint64_t revision)noexcept{
        if(!current_||current_->revision!=revision)return false;
        bound_[slot]=current_;return true;
    }
    template<class Fits> std::shared_ptr<T> acquire(Fits fits){
        for(auto& v:entries_)if(v.use_count()==1&&fits(*v))return v;
        for(auto& v:entries_)if(v.use_count()==1)return v;
        if(entries_.size()>=Frames+1)throw std::logic_error("immutable item versions still referenced");
        auto v=std::make_shared<T>();entries_.push_back(v);return v;
    }
    void publish(size_t slot,const std::shared_ptr<T>& v)noexcept{current_=v;bound_[slot]=v;}
    void addIdle(std::shared_ptr<T> v){if(entries_.size()<Frames+1)entries_.push_back(std::move(v));}
    void clearCurrent()noexcept{current_.reset();}
    void trimIdle(size_t keep){
        for(auto it=entries_.begin();it!=entries_.end()&&entries_.size()>keep;)
            if(it->use_count()==1)it=entries_.erase(it);else ++it;
    }
    // An idle entry has no frame-slot or current-version owner. Predicate
    // may account its physical allocation before dropping the pool reference.
    template<class Predicate> size_t trimIdleIf(Predicate&& predicate){
        size_t removed=0;
        for(auto it=entries_.begin();it!=entries_.end();)
            if(it->use_count()==1&&predicate(**it)){it=entries_.erase(it);++removed;}
            else ++it;
        return removed;
    }
    void clear()noexcept{for(auto& v:bound_)v.reset();current_.reset();entries_.clear();}
};
}
