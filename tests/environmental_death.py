#!/usr/bin/env python3
import argparse, pathlib, subprocess, tempfile
p=argparse.ArgumentParser();p.add_argument('--baseline',action='store_true');p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,*['-I'+str(r/'external'/s) for s in ['glad/include','opensimplex','cgltf','stb','tracy/public']]]
 if a.baseline:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=pathlib.Path(d)/'test';subprocess.run(['g++',*flags,str(r/'tests/environmental_death.cpp'),str(r/'src/physics/Liquid_Physics.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
