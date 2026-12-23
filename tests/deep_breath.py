#!/usr/bin/env python3
"""Exercise the production table, anvil session and oxygen clock on a small registry."""
import argparse, os, pathlib, subprocess, tempfile
p=argparse.ArgumentParser()
p.add_argument('--glm-include',default='/usr/include')
a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    out=pathlib.Path(d)/'deep-breath'
    flags=['-std=c++20','-O1','-pthread','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
           '-I'+str(r/'src'),'-I'+a.glm_include,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/opensimplex')]
    sources=['tests/deep_breath.cpp','src/entities/player/Inventory.cpp','src/physics/Liquid_Physics.cpp',
             'src/entities/effects/Status_Effects.cpp']
    subprocess.run([os.environ.get('CXX','c++'),*flags,*[str(r/s) for s in sources],'-o',str(out)],check=True)
    subprocess.run([str(out)],check=True)
