#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import sys
r=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
def read(p):return (r/'src'/p).read_text()
m=read('mobs/Mob_Model.cpp'); h=read('mobs/Mob_Model.h'); t=read('rendering/atlas/Texture.cpp'); g=read_game_sources(Path(__file__).resolve().parents[1]); mob=read('mobs/Mob.cpp')
load=m.split('bool Mob_Model::load_from_file',1)[1].split('void Mob_Model::upload_mesh',1)[0]
shutdown=g.split('void Game::shutdown()',1)[1]
checks={
'CPU model load does not upload geometry':'upload_mesh(' not in load,
'CPU model texture file decode':'texture->load_model_from_file(' in m,
'CPU embedded texture decode':'texture->load_model_from_memory(' in m,
'GL model replay explicitly ensures owner upload':'draw.model->ensure_gl_uploaded()' in mob,
'production model construction uses retirement factory':'auto model = Mob_Model::create();' in mob,
'factory uses owner-aware final release':'&Mob_Model::retire' in m,
'owner epoch rejects old context models':'m_gl_epoch != owner_epoch' in m,
'GL owner opened after window initialization':'Mob_Model::open_gl_owner();' in g and g.index('m_window_ptr->initialize(try_vulkan)')<g.index('Mob_Model::open_gl_owner();'),
'GL retirement drained at frame boundary':'Mob_Model::drain_gl_retired();' in g,
'GL owner closed after model cache and before context':'Mob_Model::close_gl_owner();' in shutdown and shutdown.index('m_mobs.shutdown();')<shutdown.index('Mob_Model::close_gl_owner();')<shutdown.index('m_window_ptr.reset();'),
'decoder uses thread-local orientation':'stbi_set_flip_vertically_on_load_thread(0)' in t,
}
for k,v in checks.items(): print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(not all(checks.values()))
