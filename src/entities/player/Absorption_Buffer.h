#pragma once
#include <algorithm>
#include <cstdint>

// Player-owned, fixed-tick buffer. A stronger active tier cannot be refilled
// with a weaker meal, even after all of the stronger shield has been spent.
struct Absorption_Buffer {
    static constexpr unsigned duration_ticks=120u*20u;
    unsigned ticks_left=0, points=0;
    bool enhanced=false;

    static constexpr unsigned capacity(bool stronger){return stronger?16u:4u;}
    void grant(bool stronger) noexcept {
        if(ticks_left&&enhanced&&!stronger)return;
        ticks_left=duration_ticks;
        points=capacity(stronger);
        enhanced=stronger;
    }
    void tick() noexcept { if(ticks_left&&--ticks_left==0)*this={}; }
    int pass_damage(int points_in) noexcept {
        if(points_in<=0)return 0;
        if(!ticks_left)return points_in;
        const auto used=std::min(points,static_cast<unsigned>(points_in));
        points-=used;
        return points_in-static_cast<int>(used);
    }
    // 5 bits remaining HP, 1 bit for tier, then a bounded tick count.
    [[nodiscard]] uint32_t encode() const noexcept {
        return ticks_left?(ticks_left<<6)|(enhanced?32u:0u)|points:0u;
    }
    static Absorption_Buffer decode(uint32_t value) noexcept {
        const auto ticks=value>>6, hp=value&31u;
        const bool stronger=(value&32u)!=0;
        if(!ticks||ticks>duration_ticks||hp>capacity(stronger))return {};
        return {ticks,hp,stronger};
    }
};
