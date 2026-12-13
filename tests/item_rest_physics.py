#!/usr/bin/env python3
"""Compare the actual current collision/simulation functions against pre-cache physics.
The chunk model supplies deterministic resident versions, voxel queries and edit/reload events.
"""
import argparse, os, pathlib, subprocess, tempfile
root = pathlib.Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(); p.add_argument('--sanitize',action='store_true'); p.add_argument('--glm-include'); a=p.parse_args()
s=(root/'src/entities/items/Dropped_Item.cpp').read_text()
collision=s[s.index('bool Dropped_Item_Manager::collides_at'):s.index('const Chunk* Dropped_Item_Manager::resident_chunk_at')]
new=s[s.index('void Dropped_Item_Manager::simulate(Dropped_Item&'):s.index('void Dropped_Item_Manager::try_pickup')]
old=(root/'tests/item_rest_reference.inc').read_text()
harness=(root/'tests/item_rest_fixture.inc').read_text().replace('// ACTUAL_METHODS',collision+new+old)
with tempfile.TemporaryDirectory() as d:
    src=pathlib.Path(d)/'test.cpp'; exe=pathlib.Path(d)/'test';src.write_text(harness)
    cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O2','-I'+str(root/'src'),str(src),'-o',str(exe)]
    if a.glm_include:cmd+=['-I'+a.glm_include]
    if a.sanitize:cmd+=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
    subprocess.run(cmd,check=True);subprocess.run([str(exe)],check=True)
