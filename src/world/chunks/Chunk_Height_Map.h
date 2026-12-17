#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

// Однородная карта хранит одно значение. Неоднородная карта хранит те же
// шесть бит на колонку, что и раньше, без пересечения границ машинных слов.
class Chunk_Height_Map {
public:
    static constexpr size_t count=32u*32u;
private:
    struct Packed {
        std::array<uint64_t,count/16> low;
        std::array<uint64_t,count/32> high;
    };
    static_assert(sizeof(Packed)==768);
    std::unique_ptr<Packed> dense_;
    int8_t uniform_=-1;

public:
    Chunk_Height_Map()=default;
    Chunk_Height_Map(const Chunk_Height_Map& other)
        : dense_(other.dense_?std::make_unique<Packed>(*other.dense_):nullptr),
          uniform_(other.uniform_) {}
    Chunk_Height_Map& operator=(const Chunk_Height_Map& other) {
        if(this!=&other) {
            auto copy=Chunk_Height_Map(other);
            *this=std::move(copy);
        }
        return *this;
    }
    Chunk_Height_Map(Chunk_Height_Map&&) noexcept=default;
    Chunk_Height_Map& operator=(Chunk_Height_Map&&) noexcept=default;

    void fill(int height) noexcept {
        dense_.reset();
        uniform_=int8_t(height);
    }
    size_t heap_bytes() const noexcept { return dense_?sizeof(Packed):0; }
    int operator[](size_t i) const noexcept {
        if(!dense_)return uniform_;
        const auto lo=(dense_->low[i>>4]>>((i&15u)*4u))&15u;
        const auto hi=(dense_->high[i>>5]>>((i&31u)*2u))&3u;
        return int(lo|(hi<<4u))-1;
    }
    // Dense scratch for streaming light reduction. Persistent heightmap stays packed.
    void unpack(std::array<int8_t,count>& out) const noexcept {
        if(!dense_){out.fill(uniform_);return;}
        for(size_t i=0;i<count;i+=32){
            const uint64_t a=dense_->low[i>>4],b=dense_->low[(i>>4)+1],hi=dense_->high[i>>5];
            for(unsigned j=0;j<16;++j){
                out[i+j]=int8_t(((a>>(4*j))&15u)|(((hi>>(2*j))&3u)<<4u))-1;
                out[i+16+j]=int8_t(((b>>(4*j))&15u)|(((hi>>(32+2*j))&3u)<<4u))-1;
            }
        }
    }
    // Память выделяется до изменения блока, включая составные транзакции.
    void prepare_write() {
        if(dense_)return;
        auto next=std::make_unique_for_overwrite<Packed>();
        const auto code=uint64_t(uniform_+1);
        next->low.fill((code&15u)*0x1111111111111111ull);
        next->high.fill((code>>4u)*0x5555555555555555ull);
        dense_=std::move(next);
    }
    void set(size_t i,int height) {
        if(!dense_){
            if(height==uniform_)return;
            prepare_write();
        }
        const auto code=uint64_t(height+1);
        const unsigned a=(i&15u)*4u,b=(i&31u)*2u;
        auto& lo=dense_->low[i>>4];
        auto& hi=dense_->high[i>>5];
        lo=(lo&~(uint64_t(15)<<a))|((code&15u)<<a);
        hi=(hi&~(uint64_t(3)<<b))|((code>>4u)<<b);
    }
    void assign(const std::array<int8_t,count>& heights) {
        const auto first=heights.front();
        if(std::all_of(heights.begin()+1,heights.end(),[=](int8_t h){return h==first;})){
            fill(first);
            return;
        }
        // assign заменяет всё содержимое, заполнять старым значением не надо.
        if(!dense_)dense_=std::make_unique_for_overwrite<Packed>();
        for(size_t i=0;i<count;i+=32){
            uint64_t a=0,b=0,hi=0;
            for(unsigned j=0;j<16;++j){
                const uint64_t x=uint64_t(heights[i+j]+1),y=uint64_t(heights[i+16+j]+1);
                a|=(x&15u)<<(4*j);
                b|=(y&15u)<<(4*j);
                hi|=(x>>4u)<<(2*j);
                hi|=(y>>4u)<<(32+2*j);
            }
            dense_->low[i>>4]=a;
            dense_->low[(i>>4)+1]=b;
            dense_->high[i>>5]=hi;
        }
    }
};
