#!/usr/bin/env python3
"""Check Deep Breath using the production storage codecs."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument("--glm-include", default="/usr/include")
p.add_argument("--sanitize", action="store_true")
a = p.parse_args()
r = Path(__file__).resolve().parents[1]
sources = [
    "tests/deep_breath_persistence.cpp", "src/entities/player/Inventory.cpp", "src/entities/items/Dropped_Item.cpp",
    "src/world/blocks/Block_Entity_Store.cpp", "src/world/blocks/Block_Entity.cpp",
    "src/utils/text/Json.cpp", "src/utils/logging/Logger.cpp",
    "src/utils/binary/Binary_Json.cpp", "src/world/crafting/Crop_Manager.cpp", "src/entities/effects/Status_Effects.cpp",
]
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / "deep-breath-persistence"
    flags = ["-std=c++20", "-O1", "-pthread", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
             "-I" + str(r / "src"), "-I" + a.glm_include, "-I" + str(r / "external/glad/include"),
             "-I" + str(r / "external/opensimplex")]
    if a.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
    subprocess.run([os.environ.get("CXX", "g++"), *flags, *[str(r / f) for f in sources], "-o", str(exe)], check=True)
    subprocess.run([str(exe), str(Path(d) / "chest.json")], check=True)
