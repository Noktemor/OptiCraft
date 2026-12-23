#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <utility>
#include "world/chunks/Chunk_Table.h"

namespace Chunk_Residency {
// Store only the current ticket per coordinate. The transient reservation
// belongs to the corresponding job/result, not this coordinate marker.
class Request_Set {
    struct Slot{uint64_t key=0,ticket=0;};
    static constexpr size_t capacity=512,mask=capacity-1,npos=size_t(-1);
    std::array<Slot,capacity> slots_{};
    size_t count_=0;
    static size_t home(uint64_t k)noexcept{return Chunk_Coord_Pack::hash(k)&mask;}
    static size_t distance(size_t i,uint64_t k)noexcept{return (i-home(k))&mask;}
    size_t find(uint64_t key)const noexcept{
        size_t i=home(key),d=0;
        while(d<capacity){
            const auto s=slots_[i];
            if(!s.ticket||distance(i,s.key)<d)return npos;
            if(s.key==key)return i;
            i=(i+1)&mask;++d;
        }
        return npos;
    }
public:
    bool contains(int x,int y,int z)const noexcept{return ticket(x,y,z)!=0;}
    uint64_t ticket(int x,int y,int z)const noexcept{
        const auto i=find(Chunk_Coord_Pack::pack(x,y,z));
        return i==npos?0:slots_[i].ticket;
    }
    bool matches(int x,int y,int z,uint64_t expected)const noexcept{
        return expected&&ticket(x,y,z)==expected;
    }
    bool insert(int x,int y,int z,uint64_t t)noexcept{
        if(!t||count_>=capacity*3/4)return false;
        Slot cur{Chunk_Coord_Pack::pack(x,y,z),t};
        if(find(cur.key)!=npos)return false;
        size_t i=home(cur.key),d=0;
        while(true){
            auto& s=slots_[i];
            if(!s.ticket){s=cur;++count_;return true;}
            const auto old=distance(i,s.key);
            if(old<d){std::swap(s,cur);d=old;}
            i=(i+1)&mask;++d;
        }
    }
    bool erase(int x,int y,int z)noexcept{return erase(x,y,z,ticket(x,y,z));}
    bool erase(int x,int y,int z,uint64_t expected)noexcept{
        size_t i=find(Chunk_Coord_Pack::pack(x,y,z));
        if(i==npos||!expected||slots_[i].ticket!=expected)return false;
        while(true){
            const auto next=(i+1)&mask;
            if(!slots_[next].ticket||distance(next,slots_[next].key)==0){slots_[i]={};break;}
            slots_[i]=slots_[next];i=next;
        }
        --count_;return true;
    }
    void clear()noexcept{slots_={};count_=0;}
    size_t size()const noexcept{return count_;}
    bool empty()const noexcept{return !count_;}
};
}
