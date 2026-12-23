#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
namespace Chunk_Residency {
// Non-authoritative owner-local hints, never the source of checkpoint truth.
// No pointers or allocations; instance IDs reject recycled residency slots.
struct Work_Snapshot_Hint {int x=0,y=0,z=0;uint64_t instance=0;bool operator==(const Work_Snapshot_Hint&)const=default;};
template<size_t Capacity=2048> class Work_Snapshot_Hints {
    static_assert(Capacity&&((Capacity&(Capacity-1))==0));
    std::array<Work_Snapshot_Hint,Capacity> hints_{};
    size_t head_=0,count_=0;
public:
    bool empty()const noexcept{return count_==0;}
    size_t size()const noexcept{return count_;}
    void clear()noexcept{head_=count_=0;}
    bool push(Work_Snapshot_Hint hint)noexcept{
        if(count_==Capacity)return false; // dense owner scan remains the fallback
        hints_[(head_+count_)&(Capacity-1)]=hint;++count_;return true;
    }
    std::optional<Work_Snapshot_Hint> pop()noexcept{
        if(!count_)return {};
        const auto hint=hints_[head_];head_=(head_+1)&(Capacity-1);--count_;return hint;
    }
};
}
