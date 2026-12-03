#pragma once
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <deque>
#include <set>
#include <algorithm>
#include <utility>

// Single owner: fixed-tick game thread. Unloaded charges are deferred, not generated.
class Tnt_Queue {
    struct Entry {glm::ivec3 pos; uint64_t due;};
    std::deque<Entry> pending;
    std::set<std::array<int,3>> unique;
    static std::array<int,3> key(glm::ivec3 p){return {p.x,p.y,p.z};}
public:
    enum class State { Missing, Gone, Ready };
    bool arm(glm::ivec3 p,uint64_t now,uint64_t delay){
        if(!unique.insert(key(p)).second)return false;
        pending.push_back({p,now+std::max<uint64_t>(1,delay)});return true;
    }
    template<class Check,class Fire,class Move> unsigned step(uint64_t now,Check&& check,Fire&& fire,Move&& move){
        unsigned fired=0;
        const auto visits=std::min<size_t>(pending.size(),64);
        for(size_t i=0;i<visits && fired<1;++i){
            auto e=pending.front();pending.pop_front();
            auto state=check(e.pos);
            if(state==State::Missing){pending.push_back(e);continue;}
            if(state==State::Gone){unique.erase(key(e.pos));continue;}
            // Primed charges are dynamic even while their fuse is running.
            // The mover only accepts loaded destinations and updates both block cells.
            const auto new_pos=move(e.pos);
            if(new_pos!=e.pos){
                const auto old_key=key(e.pos),next_key=key(new_pos);
                if(!unique.contains(next_key)){
                    unique.erase(old_key);unique.insert(next_key);e.pos=new_pos;
                }
            }
            if(e.due>now){pending.push_back(e);continue;}
            unique.erase(key(e.pos));++fired;fire(e.pos);
        }
        return fired;
    }
    template<class Check,class Fire> unsigned step(uint64_t now,Check&& check,Fire&& fire){
        return step(now,std::forward<Check>(check),std::forward<Fire>(fire),
                    [](glm::ivec3 p){return p;});
    }
    void cancel(glm::ivec3 p){
        if(!unique.erase(key(p)))return;
        std::erase_if(pending,[&](const Entry& e){return e.pos==p;});
    }
    void clear(){pending.clear();unique.clear();}
    size_t size()const{return pending.size();}
};
