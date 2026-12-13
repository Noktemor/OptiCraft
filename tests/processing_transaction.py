#!/usr/bin/env python3
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-zip',type=pathlib.Path);p.add_argument('--before',action='store_true');p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);old=t/'old';store=r/'src/world/blocks/Block_Entity_Store.cpp';flags=['-std=c++20','-O2','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d]
 if a.before:
  if not a.baseline_zip:p.error('--before requires --baseline-zip')
  with zipfile.ZipFile(a.baseline_zip) as z:
   def content(f):return z.read(next(n for n in z.namelist() if n.endswith('/src/'+f))).decode()
   for f in ['world/crafting/Infusion.h','world/blocks/Block_Entity_Store.cpp']:
    dst=old/f;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_text(content(f))
   s=content('world/chunks/Chunk_Manager.cpp');s=s[s.index('void Chunk_Manager::update_block_entities'):];s=s[s.index('        Item_Stack& input ='):s.index('        // Активная текстура печи:')]
   (t/'legacy_furnace.inc').write_text('static Furnace::Events legacy_tick(Block_Entity& entity,float delta_time,const Smelting_Registry& smelting){ Furnace::Events events; constexpr int k_max_stack=64; int pos=0;auto emit=[&](int,bool done){if(done)events.completed=true;else events.ignited=true;};\n'+s+'\nreturn events;}')
  store=old/'world/blocks/Block_Entity_Store.cpp';flags=['-I'+str(old),'-DBASELINE']+flags
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';src=r/'src';subprocess.run(['g++',*flags,str(r/'tests/processing_transaction.cpp'),str(store),str(src/'world/blocks/Block_Entity.cpp'),str(src/'utils/text/Json.cpp'),str(src/'utils/binary/Binary_Json.cpp'),str(src/'entities/effects/Status_Effects.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out),str(t/'snapshot.json')]).returncode)
