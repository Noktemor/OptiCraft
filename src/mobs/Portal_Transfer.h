#pragma once
#include <algorithm>
#include <memory>
#include <new>
#include <vector>

// All allocation happens before the first ownership change. Both vectors belong
// to the simulation owner; no callbacks or other mutations may intervene.
namespace Portal_Transfer {
// Stage model construction on the simulation owner, without destroying or
// reallocating either source list. No other observer may run inside load.
// Swap back on every failure (including exceptions); publish only later.
template<class A,class B,class Load>
bool stage_lists(A& live_a,B& live_b,A& staged_a,B& staged_b,Load&& load) noexcept {
    if(!staged_a.empty()||!staged_b.empty())return false;
    live_a.swap(staged_a);live_b.swap(staged_b);
    bool ok=false;
    try {ok=load();}catch(...){}
    live_a.swap(staged_a);live_b.swap(staged_b);
    if(!ok){staged_a.clear();staged_b.clear();}
    return ok;
}

template<class T, class Predicate>
void prepare(std::vector<std::unique_ptr<T>>& batch,
             const std::vector<std::unique_ptr<T>>& source, Predicate selected) {
    batch.reserve(static_cast<std::size_t>(std::count_if(source.begin(), source.end(), selected)));
}
template<class T, class Predicate, class OnDetach>
void extract_prepared(std::vector<std::unique_ptr<T>>& batch,
                      std::vector<std::unique_ptr<T>>& source,
                      Predicate selected, OnDetach on_detach) noexcept {
    std::size_t kept=0;
    for(std::size_t i=0;i<source.size();++i){
        auto& object=source[i];
        if(selected(object)){
            on_detach(object.get());
            batch.push_back(std::move(object));
        }else{
            if(kept!=i)source[kept]=std::move(object);
            ++kept;
        }
    }
    source.resize(kept);
}
template<class T>
void reserve_arrival(std::vector<std::unique_ptr<T>>& target,
                     const std::vector<std::unique_ptr<T>>& batch) {
    if (batch.size() > target.max_size() - target.size()) throw std::bad_alloc{};
    target.reserve(target.size() + batch.size());
}
template<class T>
void append_prepared(std::vector<std::unique_ptr<T>>& target,
                     std::vector<std::unique_ptr<T>>& batch) noexcept {
    for (auto& object : batch) target.push_back(std::move(object));
    batch.clear();
}
}
