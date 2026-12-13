#!/usr/bin/env python3
from pathlib import Path
p=Path(__file__).resolve().parents[1]; g=(p/'src/core/game/Game.cpp').read_text()
def body(a,b): return g[g.index(a):g.index(b,g.index(a))]
def ordered(s,*parts):
    i=0
    for part in parts:
        i=s.find(part,i)
        if i<0:return False
        i+=len(part)
    return True
save=body('bool Game::save_world()', 'bool Game::close_world()')
load=body('bool Game::load_world(', 'void Game::setup_world_objects(')
switch=body('bool Game::switch_dimension(', 'bool Game::construct_portal_at(')
loader=body('bool Game::load_dimension_deferred_breaks(', 'bool Game::load_dimension_drops(')
checks={
 'snapshot journal before checkpoint':ordered(save,'snapshot(dimension_data_file("deferred_breaks")','if (!ok || !m_world_file.save','m_world_checkpoint.commit()'),
 'missing chunks do not gate saves': 'm_deferred_break_effects.size()' not in save and 'retry_deferred_break_effects()' not in save,
 'journal validated before constructing world':ordered(load,'load_dimension_deferred_breaks','return false;','setup_world_objects('),
 'destination validated before source commit and reload':ordered(switch,'load_dimension_deferred_breaks(name,destination_breaks)','if (!save_world()) return false;','m_world_settings.dimension = name','m_deferred_break_effects=std::move(destination_breaks)','reload_world('),
 'per-dimension suffix': 'dimension=="overworld"' in loader and '"deferred_breaks"+suffix+".txt"' in loader,
 'missing legacy file accepted, malformed rejected':ordered(loader,'if(exists)','!staged.load(in))return false','result=std::move(staged)'),
 'world teardown clears journal': 'm_deferred_break_effects.clear();' in body('void Game::teardown_world(', 'bool Game::save_world()'),
 'retry independent of UI and actions':ordered(g,'const bool clean=flush_broken_block_effects();','retry_deferred_break_effects();','if (clean && m_tick_player_actions'),
}
for k,v in checks.items():print(('PASS' if v else 'FAIL'),k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
