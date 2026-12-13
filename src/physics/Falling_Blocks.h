#pragma once
// Budgeted, tick-driven granular-block simulation. Only loaded chunks are touched.
// New block edits wake columns immediately; a rolling local probe also finds generated
// unsupported sand/gravel after chunk streaming without scanning the entire world.
#include "world/blocks/Block_Types.h"
#include "world/blocks/Color_Workshop.h"
#include "world/blocks/Banner_Rules.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <map>

class Falling_Blocks {
public:
    struct Cell { Block_Types type=Block_Types::Air; uint8_t meta=0; };
    static constexpr size_t kMovesPerTick=24;
    static constexpr size_t kChecksPerTick=128;
    static constexpr size_t kProbePerTick=96;
    static constexpr size_t kMaxQueued=16384;

    static bool granular(Block_Types t) {
        return t==Block_Types::Sand || t==Block_Types::Red_Sand ||
               t==Block_Types::Gravel || t==Block_Types::Echo_Sand || Color_Workshop::powder(t);
    }
    static bool replaceable(Block_Types t) {
        return t==Block_Types::Air || t==Block_Types::Water;
    }
    void notify(glm::ivec3 p) {
        (void)try_notify(p);
    }
    // Reliable callers retain their journal until both coordinates have been
    // admitted. Repeating an already admitted coordinate is harmless.
    bool try_notify(glm::ivec3 p) {
        const bool cell=enqueue(p);
        const bool above=p.y>=Config::world_max_y || enqueue(p+glm::ivec3(0,1,0));
        return cell && above;
    }
    void clear(){m_pending.clear();m_seen.clear();m_probe=0;}
    size_t pending() const{return m_pending.size();}

    template<class Read,class Move>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move){
        return tick(around,read,move,[](glm::ivec3,Block_Types){return false;});
    }

    // Read returns nullopt for an unloaded chunk; move is a guarded two-cell
    // transaction performed on the game thread, after both reads succeeded.
    template<class Read,class Move,class Harden>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move,Harden&& harden){
        return tick(around,read,move,harden,[](glm::ivec3,Cell){return false;});
    }
    template<class Read,class Move,class Harden,class Unhang>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move,Harden&& harden,Unhang&& unhang){
        return tick(around,read,move,harden,unhang,[](glm::ivec3,Cell){});
    }
    template<class Read,class Move,class Harden,class Unhang,class Land>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move,Harden&& harden,Unhang&& unhang,Land&& land){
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
                if(c&&(granular(c->type)||Banner_Rules::is_banner(c->type)))enqueue(p);
            }
        }
        const size_t visits=std::min(kChecksPerTick,m_pending.size());
        size_t moved=0;
        for(size_t i=0;i<visits&&moved<kMovesPerTick;++i){
            const auto p=m_pending.front();m_pending.pop_front();
            const auto moving=m_seen.extract(key(p)).mapped();
            const auto a=read(p);
            if(!a)continue;
            if(Banner_Rules::is_banner(a->type)){if(unhang(p,*a))++moved;continue;}
            if(!granular(a->type))continue;
            const bool powder=Color_Workshop::powder(a->type);
            if(powder){
                // Exposed faces only. Flowing water and a source both wet the powder;
                // air below still permits a dry block to fall into a pool later.
                const std::array<glm::ivec3,5> adjacent={{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0}}};
                const bool wet=std::ranges::any_of(adjacent,[&](glm::ivec3 offset){
                    const auto c=read(p+offset);
                    return c&&c->type==Block_Types::Water;
                });
                if(wet){
                    if(harden(p,Color_Workshop::hardened(a->type)))++moved;
                    else enqueue(p);
                    continue;
                }
            }
            if(p.y<=Config::world_min_y)continue;
            const auto below=p-glm::ivec3(0,1,0);
            const auto b=read(below);
            const bool had_moved=moving==a->type;
            if(!b){
                // Не принимаем незагруженный чанк за опору.
                if(had_moved)enqueue(p,moving);
                continue;
            }
            if(!replaceable(b->type)){
                if(had_moved){
                    const auto support=m_seen.find(key(below));
                    if(support!=m_seen.end()&&support->second==b->type)enqueue(p,moving);
                    else land(p,*b);
                }
                continue;
            }
            const bool into_water=powder&&b->type==Block_Types::Water;
            const Cell destination=into_water?Cell{Color_Workshop::hardened(a->type),0}:*a;
            if(move(p,below,destination,*b)){
                ++moved;
                // Не объявляем посадку сразу после перемещения: опора
                // могла сама сдвинуться до следующего тика.
                enqueue(below,into_water?Block_Types::Air:destination.type);
                if(p.y<Config::world_max_y)enqueue(p+glm::ivec3(0,1,0)); // stacked blocks
            }else if(had_moved)enqueue(p,moving);
        }
        return moved;
    }
private:
    static std::array<int,3> key(glm::ivec3 p){return {p.x,p.y,p.z};}
    bool enqueue(glm::ivec3 p,Block_Types moving=Block_Types::Air){
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return true;
        const auto k=key(p);
        if(const auto existing=m_seen.find(k);existing!=m_seen.end()){
            if(moving!=Block_Types::Air)existing->second=moving;
            return true;
        }
        if(m_pending.size()>=kMaxQueued)return false;
        auto [it,inserted]=m_seen.try_emplace(k,moving);
        if(inserted) {
            try { m_pending.push_back(p); }
            catch (...) { m_seen.erase(it); throw; }
        }
        return true;
    }
    std::deque<glm::ivec3> m_pending;
    // Air означает обычную пробу; материал здесь есть только после
    // зафиксированного перемещения, не после notify или стриминга.
    std::map<std::array<int,3>,Block_Types> m_seen;
    uint32_t m_probe=0;
};
