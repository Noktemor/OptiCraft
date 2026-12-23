#pragma once

#include "utils/concurrency/Indexed_Deadline_Queue.h"
#include "utils/configs/Config_World.h"
#include "math/Hash_Utils.h"
#include <glm/glm.hpp>
#include <array>
#include <cassert>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

// Ticks belong to a resident chunk section, not to a historical world-wide
// heap. A small global heap orders the exact heads of the section heaps by
// (deadline, sequence), so the order of live cells is identical to the
// original indexed heap. Unloading a section retires its complete schedule;
// the normal arrival pass reconstructs ticks from saved block state.
class Section_Fluid_Queue {
    static_assert(Config::chunk_size==32&&Config::chunk_height==32);
    static constexpr size_t none=static_cast<size_t>(-1);
    using Key=glm::ivec3;
    struct Cell {uint64_t due,sequence;uint16_t voxel;};
    static bool earlier(const Cell& a,const Cell& b)noexcept {
        return a.due!=b.due?a.due<b.due:a.sequence<b.sequence;
    }
    static int section_of(int v)noexcept{return v>=0?v/32:(v+1)/32-1;}
    static Key section(Key p)noexcept{return {section_of(p.x),section_of(p.y),section_of(p.z)};}
    static uint16_t voxel(Key p)noexcept{
        return uint16_t((uint32_t(p.x)&31u)|((uint32_t(p.z)&31u)<<5)|((uint32_t(p.y)&31u)<<10));
    }
    static Key world(Key s,uint16_t v)noexcept{
        return {s.x*32+int(v&31u),s.y*32+int(v>>10),s.z*32+int((v>>5)&31u)};
    }

    // For sparse sections a short linear scan needs no index at all. A
    // dense section uses paged 16-bit heap indices rather than one separate
    // hash node per world-coordinate voxel (zero = no entry).
    struct Index {
        using Page=std::array<uint16_t,512>;
        std::array<std::unique_ptr<Page>,64> pages{};
        void ensure(uint16_t v){
            auto& p=pages[v>>9];if(!p)p=std::make_unique<Page>();
        }
        size_t find(uint16_t v)const noexcept{
            const auto& p=pages[v>>9];if(!p)return none;
            const auto at=(*p)[v&511u];return at?size_t(at-1):none;
        }
        void set(uint16_t v,size_t i)noexcept{
            assert(pages[v>>9]);(*pages[v>>9])[v&511u]=i==none?0:uint16_t(i+1);
        }
        size_t payload_bytes()const noexcept{
            size_t n=sizeof(Index);for(auto& p:pages)if(p)n+=sizeof(Page);return n;
        }
    };
    struct Local {
        std::vector<Cell> heap;
        std::unique_ptr<Index> index;
        static constexpr size_t inline_search=16;
        size_t size()const noexcept{return heap.size();}
        bool empty()const noexcept{return heap.empty();}
        const Cell& top()const noexcept{return heap.front();}
        size_t find(uint16_t v)const noexcept{
            if(index)return index->find(v);
            for(size_t i=0;i<heap.size();++i)if(heap[i].voxel==v)return i;
            return none;
        }
        void place(size_t i,Cell c)noexcept{heap[i]=c;if(index)index->set(c.voxel,i);}
        void up(size_t i)noexcept{
            Cell c=heap[i];
            while(i){const size_t p=(i-1)/2;if(!earlier(c,heap[p]))break;place(i,heap[p]);i=p;}
            place(i,c);
        }
        void down(size_t i)noexcept{
            Cell c=heap[i];
            while(i*2+1<heap.size()){
                size_t a=i*2+1;if(a+1<heap.size()&&earlier(heap[a+1],heap[a]))++a;
                if(!earlier(heap[a],c))break;place(i,heap[a]);i=a;
            }
            place(i,c);
        }
        bool schedule(uint16_t v,uint64_t due,uint64_t seq){
            const auto at=find(v);
            if(at!=none){
                if(heap[at].due<=due)return false;
                heap[at].due=due;heap[at].sequence=seq;up(at);return true;
            }
            if(!index&&heap.size()>=inline_search){
                auto fresh=std::make_unique<Index>();
                for(size_t i=0;i<heap.size();++i){fresh->ensure(heap[i].voxel);fresh->set(heap[i].voxel,i);}
                index=std::move(fresh);
            }
            if(index)index->ensure(v); // allocate before queue mutation
            const auto i=heap.size();
            assert(i<32768);
            heap.push_back({due,seq,v});
            if(index)index->set(v,i);
            up(i);
            return true;
        }
        Cell pop()noexcept{
            assert(!heap.empty());const Cell c=heap.front();
            if(index)index->set(c.voxel,none);
            if(heap.size()==1){heap.pop_back();return c;}
            const Cell last=heap.back();heap.pop_back();place(0,last);down(0);return c;
        }
        size_t payload_bytes()const noexcept{return sizeof(Local)+heap.capacity()*sizeof(Cell)+(index?index->payload_bytes():0);}
    };
    std::unordered_map<Key,Local,Chunk_Key_Hash> sections_;
    Indexed_Deadline_Queue<Key,Chunk_Key_Hash> heads_;
    size_t count_=0;
public:
    struct Entry {uint64_t due,sequence;Key position;};
    bool empty()const noexcept{return count_==0;}
    size_t size()const noexcept{return count_;}
    size_t section_count()const noexcept{return sections_.size();}
    uint64_t next_due()const noexcept{return heads_.top().due;}
    Entry top()const noexcept{
        const auto& h=heads_.top();const auto& c=sections_.find(h.position)->second.top();
        return {c.due,c.sequence,world(h.position,c.voxel)};
    }
    bool schedule(Key p,uint64_t due,uint64_t seq){
        const auto s=section(p);const auto v=voxel(p);
        auto [it,inserted]=sections_.try_emplace(s);
        auto& local=it->second;
        const size_t before=local.size();
        try {
            if(!local.schedule(v,due,seq)){assert(!inserted);return false;}
            const auto& c=local.top();
            if(inserted){
                const bool ok=heads_.schedule(s,c.due,c.sequence);assert(ok);(void)ok;
            }else{
                const bool ok=heads_.replace_deadline(s,c.due,c.sequence);assert(ok);(void)ok;
            }
        }catch(...){if(inserted)sections_.erase(it);throw;}
        count_+=local.size()-before;
        return true;
    }
    Entry pop()noexcept{
        assert(!empty());
        const auto s=heads_.top().position;
        auto it=sections_.find(s);assert(it!=sections_.end());
        const Cell c=it->second.pop();--count_;
        if(it->second.empty()){heads_.erase(s);sections_.erase(it);}
        else{
            const auto& n=it->second.top();const bool ok=heads_.replace_deadline(s,n.due,n.sequence);assert(ok);(void)ok;
        }
        return {c.due,c.sequence,world(s,c.voxel)};
    }
    size_t retire_section(Key s)noexcept{
        auto it=sections_.find(s);if(it==sections_.end())return 0;
        const size_t n=it->second.size();count_-=n;
        heads_.erase(s);sections_.erase(it);return n;
    }
    void clear()noexcept{heads_.clear();sections_.clear();count_=0;}
    size_t payload_bytes()const noexcept{
        size_t n=heads_.payload_bytes()+sections_.bucket_count()*sizeof(void*);
        for(const auto& i:sections_)n+=i.second.payload_bytes()+sizeof(Key);
        return n;
    }
};
