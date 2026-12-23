#pragma once
#include <cstdint>

// Owner-only readiness. This is a compact global propagation snapshot, not a
// proof that any particular saved light revision is valid. Checkpoint IO is
// independent of propagation and intentionally not included.
struct Light_Work_State {
    enum Phase:uint16_t {
        SkyColumns=1u<<0, SkySlice=1u<<1, SkySeams=1u<<2,
        SkyEdits=1u<<3, SkyLocal=1u<<4,
        BlockArrival=1u<<5, BlockSeed=1u<<6, BlockFrontier=1u<<7,
        BlockLocal=1u<<8, FluidRegions=1u<<9, FluidQueue=1u<<10, SkyDormant=1u<<11
    };
    uint16_t mask=0;
    constexpr void set(Phase p,bool pending)noexcept{if(pending)mask|=p;else mask&=uint16_t(~p);}
    // Dormant edits belong to unloaded columns and re-arm on arrival.
    // They cannot change resident light until that dependency is active.
    constexpr uint16_t active_mask()const noexcept{return mask&uint16_t(~SkyDormant);}
    constexpr bool has_dormant()const noexcept{return (mask&SkyDormant)!=0;}
    constexpr bool stable()const noexcept{return active_mask()==0;}
    constexpr bool sky_pending()const noexcept{return (mask&(SkyColumns|SkySlice|SkySeams|SkyEdits|SkyLocal))!=0;}
    constexpr bool block_pending()const noexcept{return (mask&(BlockArrival|BlockSeed|BlockFrontier|BlockLocal|FluidRegions|FluidQueue))!=0;}
};
