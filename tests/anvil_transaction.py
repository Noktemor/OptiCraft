#!/usr/bin/env python3
"""Compile real container and inventory code, with a small test registry."""
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-zip',required=True,type=pathlib.Path);p.add_argument('--before',action='store_true');p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);old=t/'old';files=['world/enchanting/Anvil.h','world/blocks/Container_Session.h']
 with zipfile.ZipFile(a.baseline_zip) as z:
  for f in files:
   n=next(n for n in z.namelist() if n.endswith('/src/'+f));dst=old/f;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(z.read(n))
 (t/'legacy_anvil.inc').write_text((old/files[0]).read_text().replace('namespace Anvil {','namespace Legacy_Anvil {'))
 flags=['-std=c++20','-O2','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d]
 if a.before:flags=['-I'+str(old),'-DBASELINE']+flags
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/anvil_transaction.cpp'),str(r/'src/entities/player/Inventory.cpp'),str(r/'src/entities/effects/Status_Effects.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
