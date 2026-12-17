#!/usr/bin/env bash
# Ограниченный тестовый стенд: реальные Chunk_IO/Region_File/World_File/палитра;
# GLM и каталог блоков заменены минимальным fixture (Air..Stone), без графики.
# Usage: ./tools/run_storage_regressions.sh [source-root] [test-source]
set -euo pipefail
root=$(cd "${1:-$(dirname "$0")/..}" && pwd)
test_src=${2:-"$root/tests/storage_failures.cpp"}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/glm"
cat >"$tmp/glm/glm.hpp" <<'CPP'
#pragma once
namespace glm { struct ivec3 { int x{},y{},z{}; constexpr ivec3(int a=0,int b=0,int c=0):x(a),y(b),z(c){} constexpr bool operator==(const ivec3&) const = default; }; struct vec3 { float x{},y{},z{}; constexpr vec3(float v=0):x(v),y(v),z(v){} }; struct vec4 { float x{},y{},z{},w{}; constexpr vec4(float v=0):x(v),y(v),z(v),w(v){} }; }
CPP
# Use the actual unmodified palette implementation from the selected revision.
{
  printf '#include "world/chunks/Chunk.h"\n#include <algorithm>\n#include <cstring>\n#include <limits>\n'
  awk '/^void Chunk_Block_Grid::apply_bits/{p=1} /^Chunk::Chunk\(/{p=0} p' "$root/src/world/chunks/Chunk.cpp"
} >"$tmp/grid.cpp"
cat >"$tmp/registry.cpp" <<'CPP'
#include "world/blocks/Block_Types.h"
Block_Registry::Block_Registry(){m_properties.resize(6);for(auto& p:m_properties)p.name="test";
#ifdef OPTICRAFT_TEST_LOCAL_LIGHT_REGISTRY
m_sky_transparent_flat[0]=true;m_light_emission_flat[3]=15;
#endif
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
CPP
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG -pthread ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "$test_src" \
  "$root/src/world/storage/Chunk_IO.cpp" "$root/src/world/storage/Region_File.cpp" "$root/src/world/storage/World_File.cpp" \
  "$tmp/grid.cpp" "$tmp/registry.cpp" -o "$tmp/storage_regressions"
timeout 30 "$tmp/storage_regressions"
