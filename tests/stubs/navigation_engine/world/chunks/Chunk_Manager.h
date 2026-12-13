#pragma once
#include "world/blocks/Block_Types.h"
#include <atomic>
#include <functional>
#include <new>

class Chunk_Manager;
class Chunk {
public:
    const Chunk_Manager* world;
    bool underground;
    const Chunk& get_blocks() const {return *this;}
    bool is_uniform() const;
    Block_Types uniform_block() const;
    Block_Types get_block(int,int,int) const;
    uint8_t get_meta(int,int,int) const {return 0;}
};
class Chunk_Manager {
public:
    mutable std::atomic<size_t> reads{0},fallback_reads{0},lookups{0};
    mutable std::atomic<bool> fail{false};
    std::function<void()> on_first_read;
    bool missing_positive_x=false, uniform=false;
    Chunk above{this,false},below{this,true};
    const Chunk* get_chunk(int x,int y,int) const {
        ++lookups;
        if(missing_positive_x&&x>=1)return nullptr;
        return y<0?&below:&above;
    }
    Block_Types touch(bool underground) const {
        if (reads.fetch_add(1)==0 && on_first_read) on_first_read();
        if (fail.exchange(false)) throw std::bad_alloc();
        return underground ? Block_Types::Stone : Block_Types::Air;
    }
    Block_Types get_block_world(int,int y,int) const {
        ++fallback_reads;
        return touch(y<0);
    }
    uint8_t get_block_meta_world(int,int,int) const { return 0; }
};
inline bool Chunk::is_uniform() const {return world->uniform;}
inline Block_Types Chunk::uniform_block() const {return underground?Block_Types::Stone:Block_Types::Air;}
inline Block_Types Chunk::get_block(int,int,int) const {return world->touch(underground);}
