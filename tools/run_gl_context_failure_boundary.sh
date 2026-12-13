#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
${CC:-cc} -I external/glad/include -c external/glad/src/gl.c -o "$work/gl.o"
${CXX:-c++} -std=c++20 -O2 -I src -I external/glad/include tests/gl_context_failure_boundary.cpp "$work/gl.o" -o "$work/mock"
"$work/mock"
python3 tests/gl_context_failure_routes.py
if [[ ${1:-} == --egl ]]; then
    # Requires EGL development headers/libraries and Mesa (or an EGL driver).
    ${CXX:-c++} -std=c++20 -O2 -I src -I external/glad/include tests/gl_context_failure_egl.cpp "$work/gl.o" -lEGL -o "$work/egl"
    EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 "$work/egl"
fi
