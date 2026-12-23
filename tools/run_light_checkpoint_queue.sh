#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
python3 - "$root/src/world/lighting/Light_System.cpp" "$work/checkpoint_queue.inc" <<'PY'
import pathlib, sys
s=pathlib.Path(sys.argv[1]).read_text()
a=s.index('void Light_System::queue_light_checkpoint(')
b=s.index('\nvoid Light_System::clear()',a)
c=s.index("\nLight_Local_Readiness::Pair Light_System::checkpoint_readiness(",a)
d=s.index("\nvoid Light_System::advance_light_checkpoints(",c)
pathlib.Path(sys.argv[2]).write_text(s[a:c]+s[d:b])
PY
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -I"$work" -I"$root/src" "$root/tests/light_checkpoint_queue.cpp" -o "$work/test"
"$work/test"
