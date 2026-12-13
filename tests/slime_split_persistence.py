#!/usr/bin/env python3
import argparse,pathlib,subprocess,tempfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--baseline-archive');p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 d=pathlib.Path(d)
 if a.baseline_archive:
  with zipfile.ZipFile(a.baseline_archive) as z:
   for name in ('Wild_Mob_Save.h','Environmental_Death.h'):
    path=d/'mobs'/name;path.parent.mkdir(exist_ok=True);path.write_bytes(z.read('OptiCraft/src/mobs/'+name))
   source=z.read('OptiCraft/src/mobs/Mobs_Update.cpp').decode()
  start=source.index('        const unsigned tier=parent->slime_tier()-1;');end=source.index('        if(committed)parent->finish_split();',start)
  helper=source[start:end].replace('const unsigned tier=parent->slime_tier()-1;const auto origin=parent->get_position();','const unsigned tier=parent_tier-1;').replace('player.position','player_position').replace('continue;','return false;',1).replace('glm::vec3(.35f,0,0)))continue;','glm::vec3(.35f,0,0)))return false;').replace('const bool committed=Environmental_Death::publish_split(m_hostiles,Hostile_Extras::child_count(parent->slime_tier()),','return Environmental_Death::publish_split(hostiles,Hostile_Extras::child_count(parent_tier),')
  helper='bool publish_slime_split(std::vector<std::unique_ptr<Hostile_Mob>>& hostiles,unsigned parent_tier,glm::vec3 origin,glm::vec3 player_position,Chunk_Manager& chunks){\n'+helper+'}\n'
 else:
  source=(r/'src/mobs/Mobs_Update.cpp').read_text();start=source.index('bool publish_slime_split(');end=source.index('template<class T> Record common_wild',start);helper=source[start:end]
 start=source.index('void Mobs_Update::save_wild(');end=source.index('void Mobs_Update::wake_wild(',start)
 (d/'slime_split_routes.inc').write_text(helper+source[start:end])
 flags=['-std=c++20','-O1','-I'+str(d),'-I'+str(r/'src'),'-I'+a.glm_include,*['-I'+str(r/'external'/s) for s in ['glad/include','opensimplex','cgltf','stb','tracy/public']]]
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=d/'test';subprocess.run(['g++',*flags,str(r/'tests/slime_split_persistence.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
