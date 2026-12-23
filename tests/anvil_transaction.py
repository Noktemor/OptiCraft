#!/usr/bin/env python3
"""Run real anvil/container/inventory code with a minimal independent test registry."""
import argparse
import pathlib
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument("--sanitize", action="store_true")
p.add_argument("--glm-include", default="/usr/include")
a = p.parse_args()
r = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    flags = [
        "-std=c++20", "-O2", "-ffunction-sections", "-fdata-sections",
        "-Wl,--gc-sections", "-I" + str(r / "src"), "-I" + a.glm_include,
    ]
    if a.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
    out = pathlib.Path(d) / "test"
    sources = [
        "tests/anvil_transaction.cpp", "src/entities/player/Inventory.cpp",
        "src/entities/effects/Status_Effects.cpp",
    ]
    subprocess.run(["g++", *flags, *(str(r / f) for f in sources), "-o", str(out)], check=True)
    raise SystemExit(subprocess.run([str(out)]).returncode)
