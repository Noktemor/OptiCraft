#pragma once
#include <algorithm>
#include <optional>
#include <string_view>
namespace Difficulty_Rules {
// Keep the three established on-disk IDs; use -1 for the added mode.
// Command numbers use Java's 0..3 convention, not storage IDs.
inline constexpr int peaceful=-1,easy=0,normal=1,hard=2;
constexpr int clamp(int x) noexcept{return std::clamp(x,peaceful,hard);}
constexpr int starvation_floor(int x) noexcept{switch(clamp(x)){case peaceful:return 20;case easy:return 10;case normal:return 1;default:return 0;}}
// Whole-HP combat state: fractions round down, with at least one HP on Easy.
constexpr int hostile_damage(int raw,int difficulty) noexcept{
    if(raw<=0)return 0;
    switch(clamp(difficulty)){case peaceful:return 0;case easy:return std::min(raw,raw/2+1);case hard:return raw+raw/2;default:return raw;}
}
constexpr std::optional<unsigned> world_id(int x) noexcept{
    if(x<peaceful||x>hard)return {};
    return unsigned(x-peaceful);
}
constexpr std::optional<int> from_world_id(unsigned x) noexcept{
    if(x>3u)return {};
    return int(x)+peaceful;
}
constexpr bool is_peaceful(int x) noexcept{return x==peaceful;}
constexpr int next(int x) noexcept{return clamp(x)==hard?peaceful:clamp(x)+1;}
constexpr std::string_view name(int x)noexcept{
    switch(clamp(x)){case peaceful:return "peaceful";case easy:return "easy";case normal:return "normal";default:return "hard";}
}
constexpr std::string_view locale_key(int x)noexcept{
    switch(clamp(x)){case peaceful:return "options.difficulty_peaceful";case easy:return "options.difficulty_easy";
        case normal:return "options.difficulty_normal";default:return "options.difficulty_hard";}
}
constexpr std::optional<int> parse(std::string_view x)noexcept{
    if(x=="peaceful"||x=="0")return peaceful;
    if(x=="easy"||x=="1")return easy;
    if(x=="normal"||x=="2")return normal;
    if(x=="hard"||x=="3")return hard;
    return {};
}
}
