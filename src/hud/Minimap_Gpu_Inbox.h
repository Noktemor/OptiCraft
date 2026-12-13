#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

// Simulation requests compact column summaries; only the graphics owner may
// query the Vulkan stream. No wait for a GPU result, no dynamic queue allocation.
class Minimap_Gpu_Inbox final {
public:
    using Cells = std::array<uint32_t,64>;
    struct Key {
        int dimension=0,x=0,z=0,y=0;
        bool cave=false;
        bool operator==(const Key&) const = default;
    };
    // Largest map scan is 17x17=289 keys; retain a complete sweep.
    static constexpr size_t capacity=512;
    static constexpr size_t per_frame=6;

    // A ready answer is consumed once. Refresh the same key for a future scan.
    // Pending or in-flight duplicates coalesce. Under pressure the oldest ready
    // answer can be discarded; a full pending queue is retried by the map scan.
    bool request(Key key, Cells& out) {
        if (!key.cave) key.y=0;
        std::lock_guard lock(mutex_);
        Entry* free=nullptr;
        Entry* oldest=nullptr;
        for(auto& e:entries_) {
            if(e.state==State::Empty) { if(!free)free=&e; continue; }
            if(e.key==key) {
                if(e.state!=State::Ready)return false;
                out=e.cells; e.state=State::Pending; e.ticket=++sequence_;
                return true;
            }
            if(e.state==State::Ready && (!oldest || e.ticket<oldest->ticket))oldest=&e;
        }
        auto* e=free?free:oldest;
        if(e) {e->key=key;e->ticket=++sequence_;e->state=State::Pending;}
        return false;
    }
    void reset() {
        std::lock_guard lock(mutex_);
        ++generation_;
        for(auto& e:entries_)e.state=State::Empty;
    }

    // Single graphics consumer. Never run the callback under the mailbox lock.
    // False results are not published, allowing normal scanning to retry them.
    template<class Query>
    size_t service(Query&& query, size_t budget=per_frame) {
        if(budget>per_frame)budget=per_frame;
        size_t count=0;
        for(;count<budget;++count) {
            auto work=take(); if(!work)break;
            Cells cells{};
            bool ready=false;
            try {ready=query(work->key,cells);}
            catch(...) {complete(*work,false,cells);throw;}
            complete(*work,ready,cells);
        }
        return count;
    }
private:
    enum class State:uint8_t {Empty,Pending,Running,Ready};
    struct Entry {Key key{};Cells cells{};uint64_t ticket=0;State state=State::Empty;};
    struct Work {Key key;size_t index;uint64_t generation,ticket;};
    std::mutex mutex_;
    std::array<Entry,capacity> entries_{};
    uint64_t generation_=0,sequence_=0;
    std::optional<Work> take() {
        std::lock_guard lock(mutex_);
        size_t index=capacity;
        for(size_t i=0;i<capacity;++i)
            if(entries_[i].state==State::Pending && (index==capacity || entries_[i].ticket<entries_[index].ticket))index=i;
        if(index==capacity)return {};
        auto& e=entries_[index];e.state=State::Running;
        return Work{e.key,index,generation_,e.ticket};
    }
    void complete(const Work& work,bool ready,const Cells& cells) {
        std::lock_guard lock(mutex_);
        auto& e=entries_[work.index];
        if(work.generation!=generation_ || e.ticket!=work.ticket || e.state!=State::Running)return;
        if(ready)e.cells=cells;
        e.state=ready?State::Ready:State::Empty;
    }
};
