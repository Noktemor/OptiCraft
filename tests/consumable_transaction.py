#!/usr/bin/env python3
"""Compare actual food route and inventory, with old/new projectile payment adapters."""
import argparse, subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--baseline',type=Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=a.project.resolve();base=a.baseline
src=(base/'Block_Interaction.cpp' if base else r/'src/world/blocks/Block_Interaction.cpp').read_text();start=src.index('    {\n',src.index('// --- Еда (Survival)'));end=src.index('\n    if (m_eat_progress',start);food=src[start:end];food=food[:food.rfind('    }')+5]
with tempfile.TemporaryDirectory() as d:
    t=Path(d);(t/'food_route.inc').write_text(food);out=t/'test'
    flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/opensimplex'),'-I'+str(r/'external/cgltf'),'-I'+str(r/'external/stb')]
    if base:flags+=['-DBASELINE']
    if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
    subprocess.run(['g++',*flags,str(r/'tests/consumable_transaction.cpp'),str(base/'Inventory.cpp' if base else r/'src/entities/player/Inventory.cpp'),str(r/'src/entities/effects/Status_Effects.cpp'),str(r/'src/entities/items/Dropped_Item.cpp'),'-o',str(out)],check=True)
    raise SystemExit(subprocess.run([str(out)]).returncode)
