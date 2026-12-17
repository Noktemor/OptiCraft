#!/usr/bin/env python3
import argparse, pathlib, subprocess, tempfile, zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline',type=pathlib.Path);p.add_argument('--glm-include',default='/usr/include');p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
def extract(s, marker):
 i=s.index(marker);j=s.index('{',s.index(') {',i));k=j+1;depth=1
 while depth:depth+=(s[k]=='{')-(s[k]=='}');k+=1
 return s[i:k]
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);base=a.baseline
 if base:
  with zipfile.ZipFile(base) as z:
   aq=z.read('OptiCraft/src/mobs/Aquatic_Mob.h').decode();drop=t/'Dropped_Item.cpp';drop.write_bytes(z.read('OptiCraft/src/entities/items/Dropped_Item.cpp'))
 else:
  aq=(r/'src/mobs/Aquatic_Mob.h').read_text();drop=r/'src/entities/items/Dropped_Item.cpp'
  s=(r/'src/mobs/Mobs_Update.cpp').read_text();i=s.index('        static std::mt19937 s_drop_rng',s.index('Mob_Result Mobs_Update::interact'));j=s.index('        const int looting',i);frag=s[i:j].replace('        bool hit = false;','').replace('        glm::vec3 attacked_position(0.0f);','');(t/'combat_strike.inc').write_text(frag)
 (t/'combat_damage.inc').write_text(extract(aq,'bool take_damage(float d,'))
 flags=['-std=c++20','-O1','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d,'-I'+str(r/'external/glad/include'),'-I'+str(r/'external/opensimplex'),'-I'+str(r/'external/cgltf'),'-I'+str(r/'external/stb')]
 if base:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/combat_reward_transaction.cpp'),str(drop),str(r/'src/entities/effects/Status_Effects.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
