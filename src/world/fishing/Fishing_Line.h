#pragma once
#include "world/fishing/Fish_Food.h"
#include "world/fishing/Lucky_Float.h"
#include "world/enchanting/Water_Call.h"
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
    [[nodiscard]] bool still_held(int selected,Block_Types main,Block_Types other,int current_water_call=0,int current_lucky_float=0) const noexcept {
        return water_call_level==current_water_call && lucky_float_level==current_lucky_float &&
            (offhand()?other==Block_Types::Fishing_Rod:selected==slot&&main==Block_Types::Fishing_Rod);
    }
    static constexpr bool can_use_offhand(Block_Types main,Tool_Type tool,Block_Types other) noexcept {
        return other==Block_Types::Fishing_Rod&&
            (main==Block_Types::Air||tool==Tool_Type::Pickaxe||tool==Tool_Type::Sword);
    }
    Phase phase=Phase::Flying;
    glm::vec3 position{},velocity{};
    glm::ivec3 water_cell{};
    unsigned age=0,timer=0;
    int slot=0,water_call_level=0,lucky_float_level=0;
    std::uint64_t hooked_item=0;
    bool open_at_bite=false;

    bool follow(glm::vec3 eye,std::optional<glm::vec3> center) {
        if(!center||glm::distance(eye,*center)>max_range||++age>4800)return false;
        position=*center;
        return true;
    }

    static Fishing_Line cast(glm::vec3 eye,glm::vec3 forward,int slot,int water_call=0,int lucky_float=0) {
        Fishing_Line s;
        s.position=eye+forward*.3f;
        s.velocity=forward*12.f+glm::vec3(0,1.25f,0);
        s.slot=slot;
        s.water_call_level=Water_Call::level_or_zero(water_call);
        s.lucky_float_level=Lucky_Float::level_or_zero(lucky_float);
        return s;
    }
    struct Cell {bool water=false,solid=false;float surface=1.f;bool still=false;};
    static Cell block_cell(Block_Types tile,uint8_t meta=0) {
        using B=Block_Types;
        if(tile!=B::Water)return {false,get_block_props(tile).is_solid||tile==B::Lava,0.f};
        const unsigned level=meta&Block_Meta::fluid_level_mask;
        const bool falling=(meta&Block_Meta::fluid_falling_bit)!=0;
        return {true,false,falling?.95f:(8-level)*.119f,!falling&&level==0};
    }
    template<class Read>
    static bool open_water(glm::ivec3 center,Read&& sample) {
        // A usable fishery has two full layers of still water and room at
        // the surface. Unloaded cells and a falling/flowing source never
        // count as confirmed open water; they do not prevent ordinary fish.
        for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z){
            const auto p=center+glm::ivec3{x,0,z};
            const auto w=sample(p),beneath=sample(p+glm::ivec3{0,-1,0}),air=sample(p+glm::ivec3{0,1,0});
            if(!w||!beneath||!air||!w->water||!beneath->water||!w->still||!beneath->still||
               air->water||air->solid)return false;
        }
        return true;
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
                    phase=Phase::Floating;timer=Water_Call::wait_ticks(next_wait(),water_call_level);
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
            phase=Phase::Floating;timer=Water_Call::wait_ticks(next_wait(),water_call_level);return Event::Missed;
        }
        const unsigned advance=1+unsigned(raining&&age%4==0);
        if(timer>advance){timer-=advance;return Event::None;}
        open_at_bite=open_water(water_cell,sample);
        phase=Phase::Bite;timer=bite_ticks;return Event::Nibble;
    }
};

namespace Fishing_Loot {
enum class Habitat { Inland, Ocean, Marsh };
constexpr Block_Types select(unsigned probability,unsigned variant,bool open=true,
                             Habitat habitat=Habitat::Inland) {
    using B=Block_Types;
    if(probability<Lucky_Float::first_junk||(!open&&probability>=Lucky_Float::first_treasure)){
        const auto local=variant%10u;
        if(habitat==Habitat::Ocean && local<5)return Fish_Food::copperfin;
        if(habitat==Habitat::Inland && local<4)return Fish_Food::silverfin;
        if(habitat==Habitat::Marsh && local<2)return Fish_Food::silverfin;
        return B::Raw_Fish;
    }
    const auto pick=variant%3;
    if(probability<Lucky_Float::first_treasure)return pick==0?B::Leather:pick==1?B::Bone:B::Stick;
    if(habitat==Habitat::Ocean)return pick==0?B::Coral_Tube:pick==1?B::Gold_Ingot:B::Enchanted_Book;
    if(habitat==Habitat::Marsh)return pick==0?B::Slimeball:pick==1?B::Woven_Cord:B::Enchanted_Book;
    return pick==0?B::Lapis_Lazuli:pick==1?B::Gold_Ingot:B::Enchanted_Book;
}
}
