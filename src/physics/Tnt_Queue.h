#pragma once
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <list>
#include <type_traits>
#include <functional>
#include <set>
#include <algorithm>
#include <utility>
#include <istream>
#include <ostream>
#include <string>
#include <limits>

// Single owner: fixed-tick game thread. Unloaded charges are deferred, not generated.
class Tnt_Queue {
    struct Entry {glm::ivec3 pos; uint64_t due;};
    std::list<Entry> pending;
    std::set<std::array<int,3>> unique;
    bool dirty=false;
    static constexpr uint64_t max_saved_delay=3600;
    static std::array<int,3> key(glm::ivec3 p){return {p.x,p.y,p.z};}
public:
    enum class State { Missing, Gone, Ready };
    static constexpr uint64_t dispensed_delay=80;
    bool arm(glm::ivec3 p,uint64_t now,uint64_t delay){
        auto [it,inserted]=unique.insert(key(p));
        if(!inserted)return false;
        try { pending.push_back({p,now+std::max<uint64_t>(1,delay)}); }
        catch (...) { unique.erase(it); throw; }
        dirty=true;return true;
    }
    // Reserve the timer before publishing the new cell so a failed
    // placement leaves neither a loose charge nor a stale fuse.
    template<class Publish>
    bool place_and_arm(glm::ivec3 p,uint64_t now,uint64_t delay,Publish&& publish){
        const bool previous_dirty=dirty;
        if(!arm(p,now,delay))return false;
        try{if(std::forward<Publish>(publish)())return true;}
        catch(...){cancel(p);dirty=previous_dirty;throw;}
        cancel(p);dirty=previous_dirty;
        return false;
    }
    template<class Check,class Fire,class Move> unsigned step(uint64_t now,Check&& check,Fire&& fire,Move&& move){
        unsigned fired=0;
        const auto visits=std::min<size_t>(pending.size(),64);
        for(size_t i=0;i<visits && fired<1;++i){
            auto it=pending.begin();
            auto& e=*it;
            auto state=check(e.pos);
            if(state==State::Missing){pending.splice(pending.end(),pending,it);continue;}
            if(state==State::Gone){unique.erase(key(e.pos));pending.erase(it);dirty=true;continue;}
            // Primed charges are dynamic even while their fuse is running.
            // The mover only accepts loaded destinations and updates both block cells.
            const auto new_pos=move(e.pos);
            if(new_pos!=e.pos){
                const auto old_key=key(e.pos),next_key=key(new_pos);
                if(!unique.contains(next_key)){
                    auto node=unique.extract(old_key);
                    node.value()=next_key;
                    unique.insert(std::move(node));e.pos=new_pos;
                }
            }
            if(e.due>now){pending.splice(pending.end(),pending,it);continue;}
            // The current entry remains owned until the blast commits. The
            // callback may append chain charges; list iterators stay valid.
            bool committed=true;
            if constexpr(std::is_void_v<std::invoke_result_t<Fire&,glm::ivec3>>) fire(e.pos);
            else committed=static_cast<bool>(fire(e.pos));
            if(!committed){pending.splice(pending.end(),pending,it);break;}
            unique.erase(key(e.pos));pending.erase(it);dirty=true;++fired;
        }
        return fired;
    }
    template<class Check,class Fire> unsigned step(uint64_t now,Check&& check,Fire&& fire){
        return step(now,std::forward<Check>(check),std::forward<Fire>(fire),
                    [](glm::ivec3 p){return p;});
    }
    bool contains(glm::ivec3 p) const { return unique.contains(key(p)); }
    void cancel(glm::ivec3 p){
        if(!unique.erase(key(p)))return;
        std::erase_if(pending,[&](const Entry& e){return e.pos==p;});
        dirty=true;
    }
    void clear(){pending.clear();unique.clear();dirty=false;}
    bool needs_snapshot()const noexcept{return dirty||!pending.empty();}
    void snapshot_written()noexcept{dirty=false;}
    void save(std::ostream& out,uint64_t now)const{
        out<<"OC_TNT_FUSES 1 "<<pending.size()<<'\n';
        for(const auto& e:pending){
            const auto left=e.due>now?e.due-now:1u;
            if(left>max_saved_delay){out.setstate(std::ios::failbit);return;}
            out<<e.pos.x<<' '<<e.pos.y<<' '<<e.pos.z<<' '<<left<<'\n';
        }
    }
    bool load(std::istream& in,uint64_t now){
        Tnt_Queue staged;
        std::string type;unsigned version=0;size_t count=0;
        if(!(in>>type>>version>>count)||type!="OC_TNT_FUSES"||version!=1)return false;
        constexpr auto lo=std::numeric_limits<int>::min()+2;
        constexpr auto hi=std::numeric_limits<int>::max()-2;
        for(size_t i=0;i<count;++i){
            glm::ivec3 p{};uint64_t left=0;
            if(!(in>>p.x>>p.y>>p.z>>left)||p.x<lo||p.x>hi||p.z<lo||p.z>hi||
               p.y<Config::world_min_y||p.y>Config::world_max_y||left==0||left>max_saved_delay||
               left>std::numeric_limits<uint64_t>::max()-now||!staged.arm(p,now,left))return false;
        }
        in>>std::ws;
        if(!in.eof()||in.bad())return false;
        pending.swap(staged.pending);unique.swap(staged.unique);dirty=false;
        return true;
    }
    size_t size()const{return pending.size();}
};
