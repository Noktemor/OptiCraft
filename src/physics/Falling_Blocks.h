#pragma once
// Budgeted, tick-driven granular-block simulation. Only loaded chunks are touched.
// New block edits wake columns immediately; a rolling local probe also finds generated
// unsupported sand/gravel after chunk streaming without scanning the entire world.
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>

class Falling_Blocks {
public:
    struct Cell { Block_Types type=Block_Types::Air; uint8_t meta=0; };
    static constexpr size_t kMovesPerTick=24;
    static constexpr size_t kChecksPerTick=128;
    static constexpr size_t kProbePerTick=96;
    static constexpr size_t kMaxQueued=16384;

    static bool granular(Block_Types t) {
        return t==Block_Types::Sand || t==Block_Types::Red_Sand ||
               t==Block_Types::Gravel || t==Block_Types::Echo_Sand;
    }
    static bool replaceable(Block_Types t) {
        return t==Block_Types::Air || t==Block_Types::Water;
    }
    void notify(glm::ivec3 p) {
        enqueue(p);
        if(p.y<Config::world_max_y)enqueue(p+glm::ivec3(0,1,0));
    }
    void clear(){m_pending.clear();m_seen.clear();m_probe=0;}
    size_t pending() const{return m_pending.size();}

    // Read returns nullopt for an unloaded chunk; move is a guarded two-cell
    // transaction performed on the game thread, after both reads succeeded.
    template<class Read,class Move>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move){
        constexpr int horizontal=15,vertical=20;
        constexpr uint32_t volume=horizontal*horizontal*vertical;
        // Probe a compact 15x15x20 volume in bounded slices. No world scans or
        // allocations proportional to draw distance / chunk count.
        for(size_t i=0;i<kProbePerTick;++i){
            const uint32_t u=(m_probe++ % volume);
            glm::ivec3 p=around+glm::ivec3(int(u%horizontal)-horizontal/2,
                                            int(u/(horizontal*horizontal))-13,
                                            int((u/horizontal)%horizontal)-horizontal/2);
            if(p.y>=Config::world_min_y&&p.y<=Config::world_max_y){
                auto c=read(p);
                if(c&&granular(c->type))enqueue(p);
            }
        }
        const size_t visits=std::min(kChecksPerTick,m_pending.size());
        size_t moved=0;
        for(size_t i=0;i<visits&&moved<kMovesPerTick;++i){
            const auto p=m_pending.front();m_pending.pop_front();m_seen.erase(key(p));
            if(p.y<=Config::world_min_y)continue;
            const auto a=read(p),b=read(p-glm::ivec3(0,1,0));
            if(!a||!b||!granular(a->type)||!replaceable(b->type))continue;
            const auto below=p-glm::ivec3(0,1,0);
            if(move(p,below,*a,*b)){
                ++moved;
                enqueue(below); // continue falling on subsequent ticks
                if(p.y<Config::world_max_y)enqueue(p+glm::ivec3(0,1,0)); // stacked blocks
            }
        }
        return moved;
    }
private:
    static std::array<int,3> key(glm::ivec3 p){return {p.x,p.y,p.z};}
    void enqueue(glm::ivec3 p){
        if(p.y<Config::world_min_y||p.y>Config::world_max_y||m_pending.size()>=kMaxQueued)return;
        if(m_seen.insert(key(p)).second)m_pending.push_back(p);
    }
    std::deque<glm::ivec3> m_pending;
    std::set<std::array<int,3>> m_seen;
    uint32_t m_probe=0;
};
