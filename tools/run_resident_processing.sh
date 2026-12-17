#!/usr/bin/env bash
# Uses the real tick body from either revision; no full game/GL context required.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/glm"
cat > "$tmp/glm/glm.hpp" <<'CPP'
#pragma once
namespace glm {
struct ivec3 {int x{},y{},z{};constexpr bool operator==(const ivec3&)const=default;constexpr ivec3 operator+(ivec3 b) const {return {x+b.x,y+b.y,z+b.z};}};
struct vec3 {float x{},y{},z{};constexpr vec3(float v=0):x(v),y(v),z(v){} constexpr vec3(ivec3 p):x(p.x),y(p.y),z(p.z){} constexpr vec3 operator+(vec3 b)const {vec3 r;r.x=x+b.x;r.y=y+b.y;r.z=z+b.z;return r;} constexpr vec3 operator-(vec3 b)const {vec3 r;r.x=x-b.x;r.y=y-b.y;r.z=z-b.z;return r;}};
struct vec4 {float x{},y{},z{},w{};constexpr vec4(float v=0):x(v),y(v),z(v),w(v){}};
inline float dot(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
}
CPP
awk '/^void Chunk_Manager::update_block_entities\(/{p=1} /^void Chunk_Manager::start_workers\(/{p=0} p' "$root/src/world/chunks/Chunk_Manager.cpp" > "$tmp/processing_body.inc"
awk '/^void Chunk_Manager::index_processing_entity\(/{p=1} /^void Chunk_Manager::sync_block_entity\(/{p=1} /^void Chunk_Manager::update_fluids\(/{p=0} p' "$root/src/world/chunks/Chunk_Manager.cpp" > "$tmp/processing_sync.inc"
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "$here/tests/resident_processing.cpp" "$root/src/world/blocks/Block_Entity.cpp" "$root/src/entities/effects/Status_Effects.cpp" -o "$tmp/test"
"$tmp/test"
