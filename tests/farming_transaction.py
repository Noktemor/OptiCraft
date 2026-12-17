#!/usr/bin/env python3
"""Run actual composter click branch, Inventory, Crop_Manager, physical drops and fire on a world adapter."""
import argparse, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--glm-include',default='/usr/include');p.add_argument('--baseline',type=Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=Path(__file__).resolve().parents[1]
src=(a.baseline/'Block_Interaction.cpp' if a.baseline else r/'src/world/blocks/Block_Interaction.cpp').read_text();start=src.index('            if (m_current_hit.block_type == Block_Types::Composter');end=src.index('            const bool top_face',start)
with tempfile.TemporaryDirectory() as d:
 t=Path(d);(t/'compost_route.inc').write_text(src[start:end]);(t/'fire_route.inc').write_text((a.baseline/'Fire_Simulation.h' if a.baseline else r/'src/physics/Fire_Simulation.h').read_text());out=t/'test';stub=r/'tests/stubs/farming_transaction'
 flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/opensimplex'),'-I'+str(r/'external/cgltf'),'-I'+str(r/'external/stb')]
 if a.baseline:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 objs=[]
 for n,src in enumerate(['tests/farming_transaction.cpp','src/world/crafting/Crop_Manager.cpp','src/entities/player/Inventory.cpp','src/entities/items/Dropped_Item.cpp']):
  obj=t/f'{n}.o';subprocess.run(['g++',*(['-I'+str(stub)] if n<2 else []),*flags,'-c',str(r/src),'-o',str(obj)],check=True);objs.append(str(obj))
 subprocess.run(['g++',*flags,'-Wl,--gc-sections',*objs,'-o',str(out)],check=True)
 raise SystemExit(subprocess.run([str(out)]).returncode)
