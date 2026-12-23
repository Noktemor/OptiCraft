#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
namespace Chunk_Residency {
struct Far_Saved_Height_Stats {size_t queries=0,reused=0;};
// One producer scan, at most 24 distinct horizontal sections. Never
// persists across generator snapshots or serves collision/authoritative data.
class Far_Saved_Height_Cache {
public:
    struct Column {
        int x=0,z=0;
        std::array<uint32_t,32> seen{};
        std::array<int,1024> heights;
        template<class Query>
        int get(int localX,int localZ,Query query,Far_Saved_Height_Stats& stats){
            const uint32_t bit=uint32_t{1}<<localX;
            const size_t i=size_t(localZ)*32+localX;
            if(seen[localZ]&bit){++stats.reused;return heights[i];}
            ++stats.queries;
            const int value=query(x*32+localX,z*32+localZ);
            heights[i]=value;seen[localZ]|=bit;return value;
        }
    };
    Column* find_or_add(int x,int z)noexcept{
        for(size_t i=0;i<count_;++i)if(columns_[i].x==x&&columns_[i].z==z)return &columns_[i];
        if(count_==columns_.size())return nullptr;
        auto& c=columns_[count_++];c.x=x;c.z=z;return &c;
    }
private:
    std::array<Column,24> columns_;
    size_t count_=0;
};
}
