#!/usr/bin/env bash
# Ограниченный тестовый стенд: реальное тело Logic_Manager::step из заданного дерева.
# Передать корень предыдущей версии первым аргументом для сравнения до/после.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/glm" "$tmp/world/chunks"
cat > "$tmp/glm/glm.hpp" <<'CPP'
#pragma once
namespace glm {
struct ivec3 {int x{},y{},z{};constexpr ivec3()=default;constexpr ivec3(int a,int b,int c):x(a),y(b),z(c){};constexpr explicit ivec3(int v):x(v),y(v),z(v){};constexpr bool operator==(const ivec3&)const=default;constexpr ivec3 operator+(ivec3 b)const{return {x+b.x,y+b.y,z+b.z};}constexpr ivec3 operator-(ivec3 b)const{return {x-b.x,y-b.y,z-b.z};}constexpr ivec3 operator-()const{return {-x,-y,-z};}constexpr ivec3& operator+=(ivec3 b){x+=b.x;y+=b.y;z+=b.z;return *this;}};
struct vec3{float x{},y{},z{};constexpr vec3()=default;constexpr explicit vec3(float v):x(v),y(v),z(v){};constexpr vec3(float a,float b,float c):x(a),y(b),z(c){};constexpr vec3(ivec3 p):x(p.x),y(p.y),z(p.z){};};
struct vec4{float x{},y{},z{},w{};};
}
CPP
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
 // Заглушка для отдельной проверки сборки адаптера Logic_Manager.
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
awk '/^Logic_Manager::World_Access make_chunk_world\(/ {exit} {print}' \
  "$source_root/src/world/logic/Logic_Manager.cpp" > "$tmp/logic_core.cpp"
extra=()
if grep -q 'flush_piston_effects' "$source_root/src/world/logic/Logic_Manager.h"; then
  extra+=("-DOPTICRAFT_PISTON_EFFECTS")
fi
if grep -q 'nc_compaction_scanned_last_step' "$source_root/src/world/logic/Logic_Manager.h"; then
  extra+=("-DOPTICRAFT_NC_COMPACTION_V2")
fi
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG "${extra[@]}" ${CXXFLAGS:-} -I"$tmp" -I"$source_root/src" \
  "$tmp/logic_core.cpp" "${OPTICRAFT_PISTON_TEST:-$here/tests/copper_piston_cascade.cpp}" -o "$tmp/copper_test"
for ((iteration=0;iteration<${OPTICRAFT_BENCH_REPEATS:-1};++iteration)); do
  "$tmp/copper_test"
done
if [[ -f "$source_root/src/world/logic/Copper_Resident_Node_Index.h" ]]; then
  "${CXX:-g++}" -std=c++20 -fsyntax-only -I"$tmp" -I"$source_root/src" \
    "$source_root/src/world/logic/Logic_Manager.cpp"
fi
