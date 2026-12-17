#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration contracts, separate from the executable transaction tests."""
import argparse
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--baseline',type=Path);a=p.parse_args();r=a.project
read=lambda path: (a.baseline/Path(path).name if a.baseline else r/path).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1]);m=read('src/mobs/Mobs_Update.cpp');b=read('src/world/blocks/Block_Interaction.cpp')
drink=g[g.index('if(is_drinkable(held)&&m_use_item==held)'):g.index('if(holding_projectile&&usable')]
shot=g[g.index('if(holding_projectile&&usable'):g.index('if(usable&&(held==B::Bow')]
eye=g[g.index('} else if (portal_item == Block_Types::Eye_Of_Ender)'):g.index('// Spawn eggs work')]
egg=g[g.index('// Spawn eggs work'):g.index('    handle_tool_impulse(delta_time);')]
insert=g[g.index('bool Game::insert_ender_eye'):g.index('// Legacy saves can have active portals')]
knight=m[m.index('m_knights.push_back(std::move(knight));',m.index('bool Mobs_Update::summon_boss')):m.index('if (kind == Boss_Kind::Moon_Princess',m.index('bool Mobs_Update::summon_boss'))]
checks={
 'drink has selected payment before feedback':'use_selected_after_commit(held' in drink and drink.index('use_selected_after_commit')<drink.index('m_audio.play'),
 'drink resets progress before attempted effect':drink.index('m_drink_progress=0',drink.index('>=.8f'))<drink.index('effects().apply'),
 'shot uses dedicated ammo transaction':'use_ammo_after_commit(B::Bow,B::Arrow,publish)' in shot,
 'throw uses selected transaction':'use_selected_after_commit(held,publish)' in shot,
 'eye payment is before audio':'use_selected_after_commit(portal_item' in eye and eye.index('use_selected_after_commit')<eye.index('m_audio.play'),
 'partial frame uses direct block commit':'return m_chunk_manager_ptr->set_block_world(clicked.x' in insert and 'return set_block_at' not in insert,
 'egg consumes only on successful publication':'use_selected_after_commit(held_egg' in egg,
 'egg uses alive and non-spectator gate':'&& usable)' in egg,
 'egg validates both resident cells':'clear_resident(cell.y) && clear_resident(cell.y+1)' in egg and 'is_chunk_loaded' in egg,
 'knight diagnostics cannot throw after publication':'try { LOG_INFO' in knight and 'catch (...)' in knight,
 'food debits selected stack':'if (inventory.consume_selected(1))' in b and 'inventory.remove_resource(held.type, 1)' not in b,
 'food timer follows selected slot':'m_eating_slot == selected' in b,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
