#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 - "$source_root/src/core/game/Game_Frame.cpp" "$tmp/captured_game_function.inc" <<'PY'
import sys
from pathlib import Path
s=Path(sys.argv[1]).read_text()
start=s.index('void Game::publish_vulkan_chunk_sources(')
end=s.index('\nvoid Game::publish_frame_view()',start)
Path(sys.argv[2]).write_text(s[start:end]+'\n')
PY
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} \
 -I"$root/tests/vulkan_source_stubs" -I"$source_root/src" -I"$tmp" \
 "$root/tests/vulkan_world_capture_harness.cpp" \
 "$source_root/src/rendering/vulkan/streaming/GpuWorldCore.cpp" \
 "$source_root/src/rendering/vulkan/streaming/VulkanGameChunkFeed.cpp" -o "$tmp/game_capture"
timeout 60s "$tmp/game_capture"
