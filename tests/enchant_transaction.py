#!/usr/bin/env python3
"""Compile real XP, offer and world metadata code; prior UI purchase adapter for baseline."""
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-zip',required=True,type=pathlib.Path);p.add_argument('--before',action='store_true');p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);old=t/'old';files=['world/enchanting/Enchanting.h','entities/player/Inventory.h','entities/player/Inventory.cpp','world/storage/World_File.h','world/storage/World_File.cpp']
 # Old Inventory.cpp and the test's identity helper must see their old
 # stack layout and codecs together, not pick up later headers by fallback.
 if a.before:files += ['entities/player/Item_Stack_Transfer.h','world/storage/Inventory_Codec.h','world/storage/Coffer_Payload.h']
 with zipfile.ZipFile(a.baseline_zip) as z:
  for f in files:
   n=next(n for n in z.namelist() if n.endswith('/src/'+f));dst=old/f;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(z.read(n))
 legacy=(old/files[0]).read_text().replace('OPTICRAFT_ENCHANTING_H','LEGACY_OPTICRAFT_ENCHANTING_H').replace('namespace Enchanting {','namespace Legacy_Enchanting {')
 (t/'legacy_enchant.inc').write_text(legacy);src=old if a.before else r/'src';flags=['-std=c++20','-O2','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(src),'-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d]
 if a.before:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/enchant_transaction.cpp'),str(src/'entities/player/Inventory.cpp'),str(src/'world/storage/World_File.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out),str(t/'world.json')]).returncode)
