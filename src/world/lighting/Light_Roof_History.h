#pragma once
#include "world/chunks/Chunk_Height_Map.h"
#include "world/lighting/Resolved_Sky_Proof.h"
#include <bit>
#include <vector>

// Owner-only summary of evicted CPU layers, retained only while a column
// remains resident. GPU authority must discard the old summary first.
// Sparse packed storage: a Y-presence bitset plus a dense, sorted array.
// Rank (popcount) resolves a layer in constant time without a hash or scan.
class Light_Roof_History {
    using Digest=Resolved_Sky_Proof::Digest;
    struct Layer { Chunk_Height_Map tops; std::optional<Digest> optics; };
    static_assert(Config::world_height_chunks<=64);
    uint64_t present_=0;
    std::vector<Layer> layers_;
    static uint64_t bit(int cy) noexcept {
        if(cy<Config::world_min_chunk_y||cy>Config::world_max_chunk_y)return 0;
        return uint64_t{1}<<(cy-Config::world_min_chunk_y);
    }
    size_t rank(uint64_t b) const noexcept {return size_t(std::popcount(present_&(b-1)));}
public:
    const Chunk_Height_Map* find(int cy) const noexcept {
        const auto b=bit(cy);
        return (present_&b)?&layers_[rank(b)].tops:nullptr;
    }
    std::optional<Digest> optics(int cy) const noexcept {
        const auto b=bit(cy);
        return (present_&b)?layers_[rank(b)].optics:std::nullopt;
    }
    void remember(int cy,const Chunk_Height_Map& tops,std::optional<Digest> optics={}) {
        const auto b=bit(cy);if(!b)return;
        const auto i=rank(b);
        Layer next{tops,optics}; // copy packed representation before mutation
        if(present_&b){layers_[i]=std::move(next);return;}
        layers_.insert(layers_.begin()+i,std::move(next));
        present_|=b; // only publish after the potentially allocating insertion
    }
    void forget(int cy) noexcept {
        const auto b=bit(cy);if(!(present_&b))return;
        layers_.erase(layers_.begin()+rank(b));
        present_&=~b;
    }
};
