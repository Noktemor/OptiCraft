#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include "world/fishing/Fishing_Item_Hook.h"

class Fishing_Line {
public:
    enum class Phase { Flying, Floating, Bite, Item };
    enum class Event { None, Landed, Nibble, Missed, Item_Hooked };
    static constexpr unsigned bite_ticks=24;
    static constexpr int max_range=32;
    static constexpr int offhand_slot=-1;
    [[nodiscard]] bool offhand() const noexcept {return slot==offhand_slot;}
    [[nodiscard]] bool still_held(int selected,Block_Types main,Block_Types other) const noexcept {
        return offhand() ? other==Block_Types::Fishing_Rod
                         : selected==slot&&main==Block_Types::Fishing_Rod;
    }
    static constexpr bool can_use_offhand(Block_Types main,Tool_Type tool,Block_Types other) noexcept {
        return other==Block_Types::Fishing_Rod&&
            (main==Block_Types::Air||tool==Tool_Type::Pickaxe||tool==Tool_Type::Sword);
    }
    Phase phase=Phase::Flying;
    glm::vec3 position{},velocity{};
    glm::ivec3 water_cell{};
    unsigned age=0,timer=0;
    int slot=0;
    std::uint64_t hooked_item=0;

    bool follow(glm::vec3 eye,std::optional<glm::vec3> center) {
        if(!center||glm::distance(eye,*center)>max_range||++age>4800)return false;
        position=*center;
        return true;
    }

    static Fishing_Line cast(glm::vec3 eye,glm::vec3 forward,int slot) {
        Fishing_Line s;
        s.position=eye+forward*.3f;
        s.velocity=forward*12.f+glm::vec3(0,1.25f,0);
        s.slot=slot;
        return s;
    }
    // The caller owns the RNG so the line does not consume randomness every tick.
    struct No_Item_Trace {
        std::optional<Fishing_Item_Hook::Contact> operator()(glm::vec3,glm::vec3,float) const {return {};}
    };
    template<class Read,class Wait,class Trace=No_Item_Trace>
    std::optional<Event> tick(glm::vec3 eye,Read&& sample,Wait&& next_wait,bool raining,Trace trace={}) {
        if(phase==Phase::Item)return {};

        if(glm::distance(eye,position)>max_range||++age>4800)return {};
        if(phase==Phase::Flying){
            if(age>96)return {};
            velocity.y-=.65f;
            const glm::vec3 travel=velocity*.05f;
            const int pieces=std::max(1,int(std::ceil(glm::length(travel)/.16f)));
            const auto latch=[&](float cap){
                if(cap<=0.f)return false;
                if(const auto hit=trace(position,travel,cap)){
                    position=hit->center;hooked_item=hit->id;phase=Phase::Item;
                    return true;
                }
                return false;
            };
            for(int i=1;i<=pieces;++i){
                const auto p=position+travel*(float(i)/pieces);
                const glm::ivec3 cell(glm::floor(p));const auto b=sample(cell);
                const bool water=b&&b->water&&p.y<=float(cell.y)+b->surface+.02f;
                if((!b||b->solid||water)&&latch(float(i-1)/pieces))return Event::Item_Hooked;
                if(!b||b->solid)return {}; // missing terrain never acts like empty sky
                if(water){
                    water_cell=cell;
                    const auto above=sample(cell+glm::ivec3(0,1,0));
                    if(!above||above->solid||above->water)return {};
                    position={p.x,float(cell.y)+b->surface+.015f,p.z};
                    phase=Phase::Floating;timer=next_wait();
                    return Event::Landed;
                }
            }
            if(latch(1.f))return Event::Item_Hooked;
            position+=travel;
            return Event::None;
        }
        const auto surface=sample(water_cell),above=sample(water_cell+glm::ivec3(0,1,0));
        if(!surface||!surface->water||!above||above->solid||above->water)return {};
        position.y=float(water_cell.y)+surface->surface+.015f;
        if(phase==Phase::Bite){
            if(timer>1){--timer;return Event::None;}
            phase=Phase::Floating;timer=next_wait();return Event::Missed;
        }
        const unsigned advance=1+unsigned(raining&&age%4==0);
        if(timer>advance){timer-=advance;return Event::None;}
        phase=Phase::Bite;timer=bite_ticks;return Event::Nibble;
    }

    struct Cell {bool water=false,solid=false;float surface=1.f;};
};

namespace Fishing_Loot {
constexpr Block_Types select(unsigned probability,unsigned variant) {
    if(probability<85)return Block_Types::Raw_Fish;
    if(probability<95)return (variant%3==0)?Block_Types::Leather:
        (variant%3==1)?Block_Types::Bone:Block_Types::Stick;
    return (variant%3==0)?Block_Types::Lapis_Lazuli:
        (variant%3==1)?Block_Types::Gold_Ingot:Block_Types::Enchanted_Book;
}
}
