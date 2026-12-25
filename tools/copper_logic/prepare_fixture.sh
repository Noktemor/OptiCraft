#!/usr/bin/env bash
# Shared compatibility fixture for comparing historical source archives.
# Current release regressions compile the production core directly in CMake.
oc_prepare_copper_fixture() {
    local source_root=$1 tmp=$2
mkdir -p "$tmp/world/chunks"
# Use the real project GLM headers; only the world IO boundary is stubbed.
cat > "$tmp/world/chunks/Chunk_Manager.h" <<'CPP'
#pragma once
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"
#include "world/blocks/Block_Entity.h"
class Chunk_Manager {
public:
 Block_Types get_block_world(int,int,int) const;
 uint8_t get_block_meta_world(int,int,int) const;
 void set_block_world(int,int,int,Block_Types,uint8_t);
 bool set_block_pair_world(glm::ivec3,glm::ivec3,Block_Types,uint8_t,uint8_t);
 glm::ivec3 get_chunk_coords_for_world(int,int,int) const;
 bool is_chunk_loaded(int,int,int) const;
 Block_Entity* get_block_entity(int,int,int);
 void ensure_hopper(glm::ivec3);
 void update_hoppers(const std::function<bool(glm::ivec3)>&);
 struct Hopper_Composter {};
 void update_hoppers(const std::function<bool(glm::ivec3)>&,
                     const std::function<bool(glm::ivec3,Block_Entity&)>&,
                     const Hopper_Composter&,
                     const std::function<void(glm::ivec3)>&);

 template<class Visitor>void for_each_loaded_chunk_position(Visitor&&) const {}
};
CPP
# Game-specific Chunk_Manager glue is type-checked separately with stubs; the
# real Logic_Manager class, rules, NC journal, snapshot and step are compiled.
awk '/^\/\/ LOGIC_WORLD_ADAPTER_BEGIN/ {exit} /^Logic_Manager::World_Access make_chunk_world\(/ {exit} {print}' \
  "$source_root/src/world/logic/Logic_Manager.cpp" > "$tmp/logic_core.cpp"
}
oc_check_copper_adapter() {
    local source_root=$1 tmp=$2
    if [[ -f "$source_root/src/world/logic/Copper_Resident_Node_Index.h" ]]; then
        "${CXX:-g++}" -std=c++20 -fsyntax-only ${CXXFLAGS:-} -I"$tmp" -I"$source_root/src" \
            "$source_root/src/world/logic/Logic_Manager.cpp"
    fi
}
