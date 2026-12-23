#pragma once
#include <array>
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstddef>
namespace River_Detail {
// Index domain <= 65536; 1024 leaf words, 16 summary words, and one
// 16-bit nonempty summary. Both integral priority-flood queues know exactly
// when they admit a unique index, so their hot insertion needs no duplicate probe.
// The ordinary vector/hierarchical queue remains available for larger inputs.
class Small_Index_Min_Queue {
    static constexpr uint32_t none=1024;
    std::array<uint64_t,1024> low_;
    std::array<uint64_t,16> middle_;
    uint32_t top_=0,min_=none;
public:
    explicit Small_Index_Min_Queue(size_t count){
        assert(count<=65536);
        const auto words=(count+63)/64;
        std::fill_n(low_.data(),words,uint64_t{0});
        std::fill_n(middle_.data(),(words+63)/64,uint64_t{0});
    }
    bool empty()const noexcept{return min_==none;}
    void push(int index)noexcept{
        const uint32_t w=uint32_t(index)>>6;
        const uint64_t bit=uint64_t{1}<<(unsigned(index)&63u);
        auto& cell=low_[w];const auto old=cell;
        assert(!(old&bit));cell=old|bit;
        if(old)return;
        min_=std::min(min_,w);
        const uint32_t group=w>>6;auto& mid=middle_[group];
        if(!mid)top_|=1u<<group;
        mid|=uint64_t{1}<<(w&63u);
    }
    int pop_min()noexcept{
        const uint32_t w=min_;assert(w!=none);
        auto& cell=low_[w];const auto bits=cell;
        const int result=int(w*64u+std::countr_zero(bits));
        cell=bits&(bits-1);
        if(cell)return result;
        const uint32_t group=w>>6;auto& mid=middle_[group];
        mid&=~(uint64_t{1}<<(w&63u));
        if(mid){min_=group*64u+std::countr_zero(mid);return result;}
        top_&=~(1u<<group);
        if(!top_){min_=none;return result;}
        const auto next=std::countr_zero(top_);min_=next*64u+std::countr_zero(middle_[next]);
        return result;
    }
};
}
