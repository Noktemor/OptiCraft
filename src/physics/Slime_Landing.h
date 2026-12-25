#pragma once
#include <cmath>
#include <optional>

namespace Slime_Landing {
enum class Support { Empty, Slime, Solid, Amber, Hay };
struct Contact {float feet;Support support;};
inline constexpr float amber_damage_scale=.2f;
inline constexpr float hay_damage_scale=.2f;
inline constexpr float damage_scale(Support support)noexcept{
    return support==Support::Amber?amber_damage_scale:support==Support::Hay?hay_damage_scale:1.f;
}
inline constexpr float contact_epsilon=.001f;
inline constexpr float restitution=.86f;
inline constexpr float min_rebound_speed=1.25f;

constexpr float rebound(float falling_speed) noexcept {
    const float v=-falling_speed*restitution;
    return v>=min_rebound_speed?v:0.f;
}

// Called only after the ordinary collision test has confirmed a descending
// contact. A higher solid row, mixed support, or unloaded cell must not
// turn into resin cushioning or a slime bounce from a lower platform.
template<class Read,class Fits>
std::optional<Contact> contact(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    if(after>=before)return {};
    const int min_x=int(std::floor(x-half+contact_epsilon)),max_x=int(std::floor(x+half-contact_epsilon));
    const int min_z=int(std::floor(z-half+contact_epsilon)),max_z=int(std::floor(z+half-contact_epsilon));
    for(int top=int(std::floor(before+contact_epsilon));float(top)>after+contact_epsilon;--top){
        Support support_kind=Support::Empty;
        for(int bx=min_x;bx<=max_x;++bx)for(int bz=min_z;bz<=max_z;++bz){
            const auto support=read(bx,top-1,bz);
            if(!support||support==Support::Solid)return {};
            if(*support!=Support::Empty){
                if(support_kind!=Support::Empty&&support_kind!=*support)return {};
                support_kind=*support;
            }
        }
        if(support_kind!=Support::Empty){
            const float feet=static_cast<float>(top)+contact_epsilon;
            return fits(feet)?std::optional<Contact>{Contact{feet,support_kind}}:std::nullopt;
        }
    }
    return {};
}
template<class Read,class Fits>
std::optional<float> surface(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    const auto hit=contact(x,z,before,after,half,read,fits);
    if(hit&&hit->support==Support::Slime)return hit->feet;
    return {};
}
}
