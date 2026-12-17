#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration checks (not a running Game). Optional baseline zip argument."""
from pathlib import Path
import sys, zipfile
root=Path(__file__).resolve().parents[1]
if len(sys.argv)>1:
    z=zipfile.ZipFile(sys.argv[1]); read=lambda p:z.read('OptiCraft/'+p).decode()
else:
    read=lambda p:(root/p).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));t=read('src/core/game/Tick.cpp');c=read('src/commands/Command_System.cpp')
checks=[]
def ck(ok,label):
    checks.append(bool(ok));print(('PASS ' if ok else 'FAIL ')+label)
def body(a,b):
    if a not in g:return ''
    x=g.index(a);return g[x:g.index(b,x)] if b in g[x:] else g[x:]
frame=body('void Game::run()','bool Game::minimap_panel_open()')
request=body('bool Game::switch_dimension(','bool Game::recover_dimension_source(')
recover=body('bool Game::recover_dimension_source(','void Game::process_dimension_transition()')
process=body('void Game::process_dimension_transition()','Dimension_Transition::Result Game::perform_dimension_switch(')
perform=body('Dimension_Transition::Result Game::perform_dimension_switch(','bool Game::construct_portal_at(')
load=body('bool Game::load_world(','void Game::setup_world_objects(')
reload=body('void Game::reload_world(','void Game::register_tick_systems(')
ck('m_application_ptr->update(m_delta_time);' in frame and 'process_dimension_transition();' in frame and frame.index('m_application_ptr->update(m_delta_time);')<frame.index('process_dimension_transition();')<frame.index('m_application_ptr->render()'),'reload after application update, before render')
ck('m_world_session.transition().request' in request and 'reload_world(' not in request,'request does not reload world')
ck('m_tick.request_frame_stop()' in request and 'if (m_stop_after_tick)' in t,'yield after whole tick')
ck('m_tick.in_tick()' in process and 'm_world_session.execute_transition' in process,'boundary guarded')
ck(all(x in perform for x in ('if (!save_world())','m_world_session.source_revision()','m_world_session.start_dimension_reload(')) and perform.index('if (!save_world())')<perform.index('m_world_session.source_revision()')<perform.index('m_world_session.start_dimension_reload('),'source digest before destructive reload')
ck('teardown_world();' in recover and 'm_world_session.restore_source(' in recover and 'm_world_session.retire(' not in recover,'recovery keeps lock and does not publish partial work')
session=read('src/core/game/World_Session.cpp'); checkpoint=read('src/world/storage/World_Checkpoint.h')
ck('restore_current(m_recovery->revision)' in session and 'pointer.previous)!=expected' in checkpoint and recover.index('restore_source(')<recover.index('activate_world_payload('),'exact source digest checked before loading live objects')
ck('Destination_Unsaved' in perform and 'm_world_session.finish_dimension_reload();' in perform and perform.index('m_world_session.finish_dimension_reload();')<perform.index('landing_saved=save_world()'),'uncertain destination save separate from rollback')
ck('std::_Exit(EXIT_FAILURE)' in process,'fatal recovery does not tick/render/save partial world')
ck('m_iso_capture_ptr.reset();' in reload and reload.index('m_iso_capture_ptr.reset();')<reload.index('m_chunk_manager_ptr->clear();'),'capture released before chunk manager')
ck('reply = "Portal: requested "' in c,'command reports request, not success')
ck(('m_frame_clock.rebase(glfwGetTime());' if 'm_frame_clock.rebase(glfwGetTime());' in g else 'm_last_frame_time=glfwGetTime();') in process,'transition time not added as simulation debt')
print(f'ROUTES {sum(checks)}/{len(checks)}');sys.exit(not all(checks))
