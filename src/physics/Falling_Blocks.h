#pragma once
// Tick-driven granular-block simulation. Each admitted block advances once per
// logical tick, independent of the number of other falling blocks. Only loaded
// chunks are touched; local discovery and external admission remain bounded.
#include "world/blocks/Block_Types.h"
#include "world/blocks/Color_Workshop.h"
#include "world/blocks/Banner_Rules.h"
#include "world/blocks/Trophy_Head.h"
#include "world/enchanting/Anvil_Wear.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <map>
#include <type_traits>

class Falling_Blocks {
    // The two-byte distance travels with the queue value, without another allocation. Ordinary
    // sand, gravel and powder always carry zero; only anvils accumulate it.
    struct Motion { Block_Types material=Block_Types::Air; uint16_t distance=0; };
public:
    struct Cell { Block_Types type=Block_Types::Air; uint8_t meta=0; };
    enum class Weak_Landing { NotApplicable, Retry, Dropped };
    static constexpr int kProbeHorizontal=15,kProbeVertical=20;
    static constexpr unsigned kProbeInterval=5;
    static constexpr size_t kMaxQueued=16384;

    static bool granular(Block_Types t) {
        return t==Block_Types::Sand || t==Block_Types::Red_Sand ||
               t==Block_Types::Gravel || t==Block_Types::Echo_Sand || Color_Workshop::powder(t) || Anvil_Wear::is_anvil(t);
    }
    static bool attached(Block_Types t) {return Banner_Rules::is_banner(t)||Trophy_Head::is_head(t);}
    static bool replaceable(Block_Types t) {
        return t==Block_Types::Air || t==Block_Types::Water;
    }
    void notify(glm::ivec3 p) {
        (void)try_notify(p);
    }
    // Reliable callers retain their journal until both coordinates have been
    // admitted. Repeating an already admitted coordinate is harmless.
    bool try_notify(glm::ivec3 p) {
        const bool cell=enqueue(p,Motion{});
        const bool above=p.y>=Config::world_max_y || enqueue(p+glm::ivec3(0,1,0),Motion{});
        return cell && above;
    }
    void clear(){m_pending.clear();m_work.clear();m_probe_center.reset();m_probe_age=0;}
    size_t pending() const{return m_pending.size()+m_work.size();}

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
        return tick(around,read,move,harden,unhang,land,
            [](glm::ivec3,Cell,Cell){return Weak_Landing::NotApplicable;});
    }
    template<class Read,class Move,class Harden,class Unhang,class Land,class Shatter>
    size_t tick(glm::ivec3 around,Read&& read,Move&& move,Harden&& harden,Unhang&& unhang,Land&& land,Shatter&& shatter){
        // Discover the entire nearby window together on movement (and every
        // fifth tick while stationary, for newly published chunks). Do not
        // trickle a falling curtain into the scheduler 96 probes at a time.
        if(!m_probe_center||*m_probe_center!=around||++m_probe_age>=kProbeInterval){
            m_probe_center=around;m_probe_age=0;
            for(int y=-13;y<kProbeVertical-13;++y)
                for(int z=-kProbeHorizontal/2;z<=kProbeHorizontal/2;++z)
                    for(int x=-kProbeHorizontal/2;x<=kProbeHorizontal/2;++x){
                        const glm::ivec3 p=around+glm::ivec3(x,y,z);
                        if(p.y<Config::world_min_y||p.y>Config::world_max_y)continue;
                        const auto c=read(p);
                        if(c&&(granular(c->type)||attached(c->type)))enqueue(p,Motion{});
                    }
        }
        // Two ordered sets separate this tick from the next. Bottom-to-top
        // order moves a whole unsupported column without a one-tick gap per
        // layer. A destination always belongs to the next tick.
        if(m_work.empty())m_work.swap(m_pending);
        else {
            // A previous callback may have thrown: retain its untouched suffix.
            while(!m_pending.empty()){
                auto node=m_pending.extract(m_pending.begin());
                auto result=m_work.insert(std::move(node));
                if(!result.inserted&&result.node.mapped().material!=Block_Types::Air)
                    result.position->second=result.node.mapped();
            }
        }
        size_t moved=0,new_wakes=0;
        auto wake_above=[&](glm::ivec3 p){
            if(p.y>=Config::world_max_y)return;
            const auto above=p+glm::ivec3(0,1,0);const auto c=read(above);
            if(!c||(!granular(c->type)&&!attached(c->type)))return;
            // Newly exposed stacked cells join this wave. The same bounded
            // admission applies after either movement or a committed drop.
            const auto ak=key(above);
            if(m_work.contains(ak))return;
            if(new_wakes<kMaxQueued){
                auto queued=m_pending.extract(ak);
                if(queued.empty())m_work.try_emplace(ak,Motion{});
                else m_work.insert(std::move(queued));
                ++new_wakes;
            }else enqueue(above,Motion{},true);
        };
        while(!m_work.empty()){
            auto node=m_work.extract(m_work.begin());
            const auto& k=node.key();
            const glm::ivec3 p(k[1],k[0],k[2]);
            const auto moving=node.mapped();
            // Recycle the extracted tree node for a retry or destination.
            // Continuous falls allocate no new queue node per block per tick.
            auto rearm=[&](glm::ivec3 at,Motion motion){
                node.key()=key(at);node.mapped()=motion;
                auto result=m_pending.insert(std::move(node));
                if(!result.inserted&&motion.material!=Block_Types::Air)result.position->second=motion;
            };
            const auto a=read(p);
            if(!a)continue;
            if(attached(a->type)){if(unhang(p,*a))++moved;continue;}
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
                    else rearm(p,moving);
                    continue;
                }
            }
            if(p.y<=Config::world_min_y)continue;
            const auto below=p-glm::ivec3(0,1,0);
            const auto b=read(below);
            const bool had_moved=moving.material==a->type;
            if(!b){
                // Не принимаем незагруженный чанк за опору.
                if(had_moved)rearm(p,moving);
                continue;
            }
            if(!replaceable(b->type)){
                if(had_moved){
                    const auto support=m_pending.find(key(below));
                    if(support!=m_pending.end()&&support->second.material==b->type){rearm(p,moving);continue;}
                }
                if(!Anvil_Wear::is_anvil(a->type)){
                    const auto result=shatter(p,*a,*b);
                    if(result==Weak_Landing::Retry){rearm(p,moving);continue;}
                    if(result==Weak_Landing::Dropped){++moved;wake_above(p);continue;}
                }
                if(had_moved){
                    if constexpr(std::is_invocable_v<Land,glm::ivec3,Cell,Cell,unsigned>)
                        land(p,*b,*a,unsigned(moving.distance));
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
                const auto distance=Anvil_Wear::is_anvil(destination.type)
                    ?uint16_t(std::min(65535u,(had_moved?unsigned(moving.distance):0u)+1u)):uint16_t(0);
                rearm(below,Motion{into_water?Block_Types::Air:destination.type,distance});
                wake_above(p);
            }else rearm(p,moving);
        }
        return moved;
    }
private:
    // Y-major ordering is the dependency order for gravity. New notifications
    // for an unvisited cell merge into the current wave; actual motion always
    // re-arms its destination in the following wave even at admission capacity.
    using Queue=std::map<std::array<int,3>,Motion>;
    static std::array<int,3> key(glm::ivec3 p){return {p.y,p.x,p.z};}
    bool enqueue(glm::ivec3 p,Motion moving,bool required=false){
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return true;
        const auto k=key(p);
        if(auto existing=m_pending.find(k);existing!=m_pending.end()){
            if(moving.material!=Block_Types::Air)existing->second=moving;
            return true;
        }
        if(moving.material==Block_Types::Air&&m_work.contains(k))return true;
        if(!required&&pending()>=kMaxQueued)return false;
        m_pending.try_emplace(k,moving);
        return true;
    }
    Queue m_pending,m_work;
    std::optional<glm::ivec3> m_probe_center;
    unsigned m_probe_age=0;
};
