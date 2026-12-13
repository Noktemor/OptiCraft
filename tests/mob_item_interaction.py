#!/usr/bin/env python3
"""Compare production right-click and sheep bodies with real inventory/drop code."""
import argparse,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--baseline',type=Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=a.project.resolve();base=a.baseline
src=(base/'Mobs_Update.cpp' if base else r/'src/mobs/Mobs_Update.cpp').read_text();start=src.index('    if (input.right_click)',src.index('Mob_Result Mobs_Update::interact('));end=src.index('    // --- Удар (ЛКМ)',start)
sheep=(base/'Passive_Animal.cpp' if base else r/'src/entities/animals/Passive_Animal.cpp').read_text();sheep=sheep.split('bool Passive_Animal::shear() {',1)[1].split('\n}',1)[0]
with tempfile.TemporaryDirectory() as d:
 t=Path(d);(t/'mob_route.inc').write_text(src[start:end]);(t/'shear_route.inc').write_text(sheep);(t/'aquatic_route.inc').write_text((base/'Aquatic_Mob.h' if base else r/'src/mobs/Aquatic_Mob.h').read_text());out=t/'test'
 flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/opensimplex'),'-I'+str(r/'external/cgltf'),'-I'+str(r/'external/stb')]
 if base:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 subprocess.run(['g++',*flags,str(r/'tests/mob_item_interaction.cpp'),str(r/'src/entities/player/Inventory.cpp'),str(r/'src/entities/items/Dropped_Item.cpp'),'-o',str(out)],check=True)
 raise SystemExit(subprocess.run([str(out)]).returncode)
