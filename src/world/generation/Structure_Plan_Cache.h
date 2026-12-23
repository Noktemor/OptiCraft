#pragma once
#include <cstddef>
#include <cstdint>
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

// Immutable, reproducible structure plans. A hit can contain a null/empty
// value (a negative site). Each family owns its small mutex and evicts one
// least-recently-used entry rather than flushing every hot plan.
// Never wait for a producer: callers may sample from the world owner as well
// as generation workers. Duplicate producers publish one retained value.
template<class T, size_t Capacity>
class Structure_Plan_Cache {
    static_assert(Capacity>0);
    using Order=std::list<int64_t>;
    struct Entry { T value; typename Order::iterator recency; };
    using Index=std::unordered_map<int64_t,Entry>;
    mutable std::mutex mutex_;
    mutable Order order_;
    mutable Index entries_;
public:
    std::optional<T> find(int64_t key) const {
        std::lock_guard lock(mutex_);
        const auto it=entries_.find(key);
        if(it==entries_.end())return {};
        order_.splice(order_.begin(),order_,it->second.recency);
        return std::optional<T>(std::in_place,it->second.value);
    }
    T publish(int64_t key,T value) {
        // A large layout's last reference may be deleted; do that after
        // dropping the mutex, not while another family or caller waits.
        typename Index::node_type evicted;
        {
            std::lock_guard lock(mutex_);
            if(const auto it=entries_.find(key);it!=entries_.end()){
                order_.splice(order_.begin(),order_,it->second.recency);
                return it->second.value;
            }
            order_.push_front(key);
            try {
                entries_.emplace(key,Entry{value,order_.begin()});
            } catch(...) {
                order_.pop_front();
                throw;
            }
            if(entries_.size()>Capacity){
                evicted=entries_.extract(order_.back());
                order_.pop_back();
            }
        }
        return value;
    }
    void clear(){
        Index old;
        Order prior;
        {
            std::lock_guard lock(mutex_);
            old.swap(entries_);
            prior.swap(order_);
        }
    }
    size_t size() const {
        std::lock_guard lock(mutex_);
        return entries_.size();
    }
};
