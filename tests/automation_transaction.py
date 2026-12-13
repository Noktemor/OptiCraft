#!/usr/bin/env python3
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-zip',type=pathlib.Path);p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1];src=r/'src'
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);logic=src/'world/logic/Logic_Manager.cpp';flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(src),'-I'+a.glm_include,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/tracy/public'),'-I'+str(r/'external/opensimplex'),'-I'+str(r/'external/cgltf'),'-I'+str(r/'external/stb')]
 if a.baseline_zip:
  old=t/'old'
  with zipfile.ZipFile(a.baseline_zip) as z:
   for f in ['world/logic/Logic_Manager.cpp','world/logic/Logic_Manager.h','world/logic/Hopper_Schedule.h']:
    dest=old/f;dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(z.read('OptiCraft/src/'+f))
  logic=old/'world/logic/Logic_Manager.cpp';flags=['-I'+str(old),'-DBASELINE']+flags
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/automation_transaction.cpp'),str(logic),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
