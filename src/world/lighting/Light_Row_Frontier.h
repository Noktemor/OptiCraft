#pragma once
#include "world/lighting/Light_Local_Readiness.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <limits>

// Sparse, resumable arrival wave. A row describes up to 32 X-adjacent voxels.
// Higher levels run before lower ones, so weaker paths need not revisit a
// voxel reached by a stronger path. Contiguous queues avoid per-node hashing.
// No resident pointers survive a slice.
class Light_Row_Frontier {
public:
    struct Key {
        int32_t cx=0,cy=0,cz=0;
        uint16_t row=0; // y*32+z
        uint8_t level=0;
        bool operator==(const Key&) const = default;
    };
    struct Node {int32_t cx,cy,cz;uint16_t voxel;uint8_t level;};
private:
    struct Entry {Key key;uint32_t mask;};
    struct Bucket {std::vector<Entry> entries;size_t head=0;};
    std::array<Bucket,16> buckets_;
    unsigned nonempty_=0;
public:
    // The same signed chunk/row addressing is used by both light channels.
    static constexpr int32_t chunk_of(int32_t v) noexcept {
        return v>=0?v/32:(v+1)/32-1;
    }
    static constexpr Node world_node(int32_t x,int32_t y,int32_t z,uint8_t level) noexcept {
        return {chunk_of(x),chunk_of(y),chunk_of(z),
            uint16_t((uint32_t(y)&31u)*1024+(uint32_t(z)&31u)*32+(uint32_t(x)&31u)),level};
    }
    void push_world(int32_t x,int32_t y,int32_t z,uint8_t level){push(world_node(x,y,z,level));}
    // One row topology for block and sky. The only optical difference is the
    // zero-loss downward edge at sky level 15. Keep level-1 receivers even
    // though they do not enter the queue again.
    template<bool Sky,class Emit> static void spread(Key source,uint32_t bits,Emit&& emit){
        if(!bits||source.level<=1||source.level>15||source.row>=1024)return;
        const int y=source.row/32,z=source.row%32;
        const uint8_t next=uint8_t(source.level-1);
        auto send=[&](int64_t cx,int64_t cy,int64_t cz,int ty,int tz,uint32_t mask,uint8_t level){
            constexpr auto lo=std::numeric_limits<int32_t>::min();
            constexpr auto hi=std::numeric_limits<int32_t>::max();
            if(mask&&cx>=lo&&cx<=hi&&cy>=lo&&cy<=hi&&cz>=lo&&cz<=hi)
                emit(Key{int32_t(cx),int32_t(cy),int32_t(cz),uint16_t(ty*32+tz),level},mask);
        };
        const int64_t x=source.cx,cy=source.cy,cz=source.cz;
        send(x,cy,cz,y,z,(bits<<1)|(bits>>1),next);
        if(bits&1u)send(x-1,cy,cz,y,z,1u<<31,next);
        if(bits>>31)send(x+1,cy,cz,y,z,1u,next);
        const uint8_t down=Sky&&source.level==15?15:next;
        send(x,cy-(y==0),cz,(y+31)&31,z,bits,down);
        send(x,cy+(y==31),cz,(y+1)&31,z,bits,next);
        send(x,cy,cz-(z==0),y,(z+31)&31,bits,next);
        send(x,cy,cz+(z==31),y,(z+1)&31,bits,next);
    }
    void push(Node n){push_row({n.cx,n.cy,n.cz,uint16_t(n.voxel>>5),n.level},uint32_t{1}<<(n.voxel&31));}
    void push_row(Key k,uint32_t mask){
        if(!mask||k.level<=1||k.level>15||k.row>=1024)return;
        auto& b=buckets_[k.level];
        if(b.head<b.entries.size()&&b.entries.back().key==k)b.entries.back().mask|=mask;
        else b.entries.push_back({k,mask});
        nonempty_|=1u<<k.level;
    }
    bool empty()const noexcept{return nonempty_==0;}
    template<class Predicate>Light_Local_Readiness::State readiness(size_t& budget,Predicate&& pred)const noexcept{
        using namespace Light_Local_Readiness;
        for(const auto& b:buckets_)for(size_t i=b.head;i<b.entries.size();++i){
            if(!budget)return State::Unknown;
            --budget;if(pred(b.entries[i].key))return State::Pending;
        }
        return State::Ready;
    }

    size_t pending_rows()const noexcept{size_t n=0;for(const auto& b:buckets_)n+=b.entries.size()-b.head;return n;}
    void clear(){for(auto& b:buckets_){b.entries.clear();b.head=0;}nonempty_=0;}
    // Budget in source lanes, not rows. Split the final row to respect even a
    // budget of one. Copy the entry before a callback can grow its vector.
    template<class Process>size_t drain(size_t budget,std::chrono::steady_clock::time_point deadline,Process&& process){
        size_t used=0,batches=0;
        while(!empty()&&used<budget){
            if((batches++&15u)==0u&&std::chrono::steady_clock::now()>=deadline)break;
            const unsigned level=std::bit_width(nonempty_)-1;
            auto& b=buckets_[level];
            const Entry entry=b.entries[b.head];
            uint32_t mask=entry.mask;
            size_t count=std::popcount(mask);
            if(count>budget-used){
                mask=0;uint32_t remaining=entry.mask;
                count=budget-used;
                for(size_t i=0;i<count;++i){const uint32_t bit=remaining&(~remaining+1u);mask|=bit;remaining^=bit;}
                b.entries[b.head].mask=remaining;
            }else if(++b.head==b.entries.size()){
                b.entries.clear();b.head=0;nonempty_&=~(1u<<level);
            }
            used+=count;
            process(entry.key,mask,[this](Key other,uint32_t bits){push_row(other,bits);});
        }
        // Bound retained dead prefixes under a continual stream of arrivals.
        for(auto& b:buckets_)if(b.head>=4096&&b.head>=b.entries.size()/2){
            b.entries.erase(b.entries.begin(),b.entries.begin()+static_cast<std::ptrdiff_t>(b.head));b.head=0;
        }
        return used;
    }
};
