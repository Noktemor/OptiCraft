#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
p=Path(__file__).resolve().parents[1]; g=read_game_sources(Path(__file__).resolve().parents[1])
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
loader=body('std::optional<Game::Prepared_World_Data> Game::prepare_world_data(', 'void Game::load_dimension_fire(')
session=(p/'src/core/game/World_Session.cpp').read_text()
checks={
 'snapshot journal before checkpoint':ordered(save,'snapshot(dimension_data_file("deferred_breaks")','if (!ok || !m_world_session.file().save','m_world_session.checkpoint().commit()'),
 'missing chunks do not gate saves': 'm_deferred_break_effects.size()' not in save and 'retry_deferred_break_effects()' not in save,
 'journal validated before constructing world':ordered(load,'prepare_world_data(candidate->metadata.file','return false;','activate_world_payload('),
 'destination validated before source commit and reload':ordered(switch,'prepare_world_data(m_world_session.file(),name)','if (!save_world())','m_world_session.settings().dimension = name','reload_world('),
 'per-dimension suffix': 'dimension=="overworld"' in session and 'World_Session::dimension_file(file,dimension,name)' in loader and 'read_optional("deferred_breaks"' in loader,
 'missing legacy file accepted, malformed rejected':ordered(loader,'if (!present) return read(nullptr);','read_optional("deferred_breaks"','prepared.breaks.load(*in)','return std::nullopt;','return prepared;'),
 'world teardown clears journal': 'm_deferred_break_effects.clear();' in body('void Game::teardown_world(', 'bool Game::save_world()'),
 'retry independent of UI and actions':ordered(g,'const bool clean=flush_broken_block_effects();','retry_deferred_break_effects();','if (clean && m_tick_player_actions'),
}
for k,v in checks.items():print(('PASS' if v else 'FAIL'),k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
