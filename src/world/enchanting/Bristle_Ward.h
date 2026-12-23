#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Bristle_Ward {
inline constexpr int max_rank=3,extra_wear=2;
inline constexpr std::uint64_t recovery_ticks=20;

struct Choice {
    std::size_t slot;
    int rank;
    bool operator==(const Choice&) const = default;
};
constexpr std::optional<Choice> strongest(const std::array<int,4>& ranks) noexcept {
    std::optional<Choice> result;
    for(std::size_t i=0;i<ranks.size();++i)
        if(ranks[i]>=1&&ranks[i]<=max_rank&&(!result||ranks[i]>result->rank))result=Choice{i,ranks[i]};
    return result;
}
constexpr bool contact_accepted(std::uint64_t actor,bool alive,int hp_before,int hp_after,
                                unsigned shield_before,unsigned shield_after) noexcept {
    return actor!=0&&alive&&(hp_after<hp_before||shield_after<shield_before);
}
struct Gate {
    constexpr bool ready(std::uint64_t tick) const noexcept {
        return !last||(tick>=*last&&tick-*last>=recovery_ticks);
    }
    constexpr void commit(std::uint64_t tick) noexcept {last=tick;}
    constexpr void reset() noexcept {last.reset();}
private:
    // Runtime only: accepted attack events never enter the world checkpoint.
    std::optional<std::uint64_t> last;
};
}
