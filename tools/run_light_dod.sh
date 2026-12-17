#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cxx="${CXX:-g++}"
# Portable by default. Pass -march=native or -march=x86-64-v3 for target ISA.
flags=(-std=c++20 -O3 -UNDEBUG -I"$root/src" "$@")
for name in local_block_light_cache light_dod light_sky_masks_payload light_height_reduction cooperative_local_block_light cooperative_local_sky_light sliced_sky_columns; do
    "$cxx" "${flags[@]}" "$root/tests/$name.cpp" -o "$work/$name"
    "$work/$name"
done
for script in run_resumable_light_bfs run_sliced_direct_sky run_resident_sky_edits run_local_sky_integration; do
    bash "$root/tools/$script.sh"
done

bash "$root/tools/run_light_row_storage.sh"

bash "$root/tools/run_light_persistent_dependencies.sh"

bash "$root/tools/run_resolved_block_light_storage.sh"

bash "$root/tools/run_resolved_sky_light_storage.sh"

bash "$root/tools/run_light_save_certificate.sh"
