#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/glm" "$tmp/world/blocks" "$tmp/world/chunks"
cat > "$tmp/glm/glm.hpp" <<'CPP'
#pragma once
namespace glm {
struct ivec2 {int x{},y{};};
struct ivec3 {int x{},y{},z{}; constexpr ivec3()=default;constexpr explicit ivec3(int a):x(a),y(a),z(a){} constexpr ivec3(int a,int b,int c):x(a),y(b),z(c){} constexpr bool operator==(const ivec3&)const=default;constexpr ivec3 operator+(ivec3 b)const{return {x+b.x,y+b.y,z+b.z};}constexpr ivec3 operator-(ivec3 b)const{return {x-b.x,y-b.y,z-b.z};}};
}
CPP
cat > "$tmp/world/blocks/Block_Types.h" <<'CPP'
#pragma once
#include <cstdint>
enum class Block_Types:std::uint16_t {Air,Stone,Water,Lava,Sponge,Wet_Sponge};
enum class Block_State {Solid,Liquid};
enum class Block_Mesh_Style {Cube,XStyle};
namespace Block_Meta {constexpr unsigned fluid_falling_bit=8,fluid_level_mask=7;}
struct Block_Properties {Block_State state=Block_State::Solid; bool is_solid=true;Block_Mesh_Style mesh_style=Block_Mesh_Style::Cube;int fluid_tick_delay=5,fluid_drop_off=1,fluid_slope_distance=4;bool fluid_infinite=true;};
inline const Block_Properties& get_block_props(Block_Types t){static const Block_Properties solid{},air{Block_State::Solid,false},water{Block_State::Liquid,false},lava{Block_State::Liquid,false,Block_Mesh_Style::Cube,30,2,2,false};switch(t){case Block_Types::Air:return air;case Block_Types::Water:return water;case Block_Types::Lava:return lava;default:return solid;}}
CPP
cat > "$tmp/world/chunks/Chunk_Manager.h" <<'CPP'
#pragma once
#include "world/fluids/Fluid_Simulator.h"
#include <unordered_map>
#include <vector>
#include <chrono>
#include <thread>
#include <utility>
struct Chunk {
    struct Data {Block_Types type;uint8_t meta;};
    std::unordered_map<glm::ivec3,Data,Chunk_Key_Hash> cells;
    Block_Types get_block(int x,int y,int z){auto it=cells.find({x,y,z});return it!=cells.end()?it->second.type:(y==0?Block_Types::Stone:Block_Types::Air);}
    uint8_t get_meta(int x,int y,int z){auto it=cells.find({x,y,z});return it!=cells.end()?it->second.meta:0;}
};
class Chunk_Manager {
public:
    Chunk chunk; Fluid_Simulator* sim=nullptr; bool loaded=false; bool reject_structure_writes=false; std::chrono::microseconds read_delay{0}; std::vector<glm::ivec3> reads;
    static int div(int x){return x/32-(x%32<0);}
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z){return {div(x),div(y),div(z)};}
    Chunk* get_chunk(int x,int y,int z){if(read_delay.count())std::this_thread::sleep_for(read_delay);reads.push_back({x,y,z});return loaded&&x==0&&y==0&&z==0?&chunk:nullptr;}
    // Стенд моделирует атомарную запись: ставит все блоки до оповещения симуляции.
    bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>& writes,
                                    std::vector<glm::ivec3>& changed){
        if(reject_structure_writes)return false;
        changed.reserve(changed.size()+writes.size());
        for(const auto& [position,type]:writes){
            chunk.cells[position]={type,0};
            changed.push_back(position);
        }
        if(sim)for(const auto& [position,type]:writes)sim->notify_changed(*this,position);
        return true;
    }
    void set_block_world(int x,int y,int z,Block_Types type,uint8_t meta=0){chunk.cells[{x,y,z}]={type,meta};if(sim)sim->notify_changed(*this,{x,y,z});}
};
CPP
mkdir -p "$tmp/world/fluids"
header="$root/src/world/fluids/Fluid_Simulator.h"
if grep -q 'queued_storage_count()' "$header"; then cp "$header" "$tmp/world/fluids/Fluid_Simulator.h"; else
    sed '/size_t pending_count() const/a\    size_t queued_storage_count() const { return m_queue.size(); }' "$header" > "$tmp/world/fluids/Fluid_Simulator.h"
fi
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "${2:-$here/tests/fluid_queue.cpp}" "$root/src/world/fluids/Fluid_Simulator.cpp" -o "$tmp/test"
"$tmp/test"
