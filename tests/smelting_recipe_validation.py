#!/usr/bin/env python3
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-zip',type=pathlib.Path);p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1];src=r/'src'
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);smelting=src/'world/crafting/Smelting.cpp'
 if a.baseline_zip:
  with zipfile.ZipFile(a.baseline_zip) as z:
   smelting=t/'Smelting.cpp';smelting.write_bytes(z.read(next(n for n in z.namelist() if n.endswith('/src/world/crafting/Smelting.cpp'))))
 flags=['-std=c++20','-O2','-I'+str(src),'-I'+a.glm_include]
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/smelting_recipe_validation.cpp'),str(smelting),str(src/'utils/text/Json.cpp'),str(src/'utils/binary/Binary_Json.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)],cwd=t).returncode)
