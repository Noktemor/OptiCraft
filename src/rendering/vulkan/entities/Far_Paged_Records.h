#pragma once
#include <memory>
#include <vector>
#include <array>
#include <cassert>
#include <span>
#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace OptiCraft::Vulkan {
// Fixed-size append pages: existing records never move, and the last page
// is the only payload slack. The page table itself is small.
template<class T,size_t PageRecords=16384> class FarPagedRecords{
    static_assert(std::is_trivially_copyable_v<T> && (PageRecords&(PageRecords-1))==0 && PageRecords>0);
public:
    FarPagedRecords()=default;
    FarPagedRecords(const FarPagedRecords&)=delete;
    FarPagedRecords& operator=(const FarPagedRecords&)=delete;
    FarPagedRecords(FarPagedRecords&& x)noexcept:pages_(std::move(x.pages_)),size_(std::exchange(x.size_,0)){}
    FarPagedRecords& operator=(FarPagedRecords&& x)noexcept{
        if(this!=&x){pages_=std::move(x.pages_);size_=std::exchange(x.size_,0);}return *this;
    }
    size_t size()const noexcept{return size_;}
    bool empty()const noexcept{return !size_;}
    size_t capacity()const noexcept{return pages_.size()*PageRecords;}
    size_t capacityBytes()const noexcept{return capacity()*sizeof(T)+pages_.capacity()*sizeof(std::unique_ptr<T[]>);}
    size_t pageCount()const noexcept{return size_?1+(size_-1)/PageRecords:0;}
    void reserve(size_t n){pages_.reserve(n?1+(n-1)/PageRecords:0);}
    void push_back(const T& v){
        const size_t p=size_/PageRecords,i=size_%PageRecords;
        if(p==pages_.size())pages_.push_back(std::make_unique_for_overwrite<T[]>(PageRecords));
        pages_[p][i]=v;++size_;
    }
    const T& operator[](size_t i)const noexcept{assert(i<size_);return pages_[i/PageRecords][i%PageRecords];}
    std::span<const T> page(size_t p)const noexcept{
        assert(p<pageCount());return {pages_[p].get(),std::min(PageRecords,size_-p*PageRecords)};
    }
    void clear()noexcept{size_=0;}
    void release() noexcept{std::vector<std::unique_ptr<T[]>>{}.swap(pages_);size_=0;}
private:
    std::vector<std::unique_ptr<T[]>> pages_;
    size_t size_=0;
};
}
