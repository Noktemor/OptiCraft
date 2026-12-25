#pragma once
#include <cstdint>
namespace Witch_Potion {
enum class Kind : uint8_t {None,Healing,Fire,Water,Speed};
inline constexpr unsigned drink_ticks=32,cooldown_ticks=120;
inline constexpr float heal=4.f,fire_seconds=180.f,water_seconds=180.f,speed_seconds=30.f;
struct Need {bool heat=false,submerged=false,far_target=false,fire_resist=false,water_breath=false,speed=false;float missing=0.f;};
inline constexpr Kind choose(Need n){
    if(n.heat&&!n.fire_resist)return Kind::Fire;
    if(n.submerged&&!n.water_breath)return Kind::Water;
    if(n.missing>=6.f)return Kind::Healing;
    if(n.far_target&&!n.speed)return Kind::Speed;
    return Kind::None;
}
inline const char* name(Kind k){switch(k){case Kind::Healing:return "healing";case Kind::Fire:return "fire";case Kind::Water:return "water";case Kind::Speed:return "speed";default:return "none";}}
struct Step {Kind began=Kind::None,completed=Kind::None;bool hold=false;};
struct State {
    Kind kind=Kind::None;unsigned remaining=0,cooldown=0;
    bool ready()const{return kind==Kind::None&&!cooldown;}
    Step tick(Kind desired){
        if(kind!=Kind::None){
            if(remaining&&--remaining)return {Kind::None,Kind::None,true};
            const auto done=kind;kind=Kind::None;cooldown=cooldown_ticks;
            return {Kind::None,done,true};
        }
        if(cooldown){--cooldown;return {};}
        if(desired==Kind::None)return {};
        kind=desired;remaining=drink_ticks;return {kind,Kind::None,true};
    }
};
}
