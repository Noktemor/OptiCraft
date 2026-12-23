from game_source_files import read_game_sources
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
h=(r/'src/world/storage/World_Checkpoint.h').read_text();g=read_game_sources(r)
clock_path=r/'src/core/app/Frame_Clock.h'; clock=clock_path.read_text() if clock_path.is_file() else ''
ap=r/'src/world/storage/World_Autosave.h'; owner=ap.read_text() if ap.is_file() else ''
def body(s,k):
 i=s.find(k);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def ordered(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
a=body(g,'void Game::process_autosave()');lifecycle=body(g,'bool Game::save_world_impl(' if 'bool Game::save_world_impl(' in g else 'bool Game::save_world()');payload=body(g,'bool Game::write_checkpoint_payload(')
s=lifecycle+payload
chunks=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
chunk=(r/'src/world/chunks/Chunk.h').read_text()
checks={
 'periodic autosave invoked at frontend frame boundary':'process_autosave();' in g,
 'preflight is a hint before the same due/ready gate':
     ordered(a,'set_autosave_preparation(m_world_session.autosave().preparation_due(','m_world_session.autosave().ready(')
     and 'm_due-std::chrono::seconds(2)' in owner and 'm_due = now + retry_delay' in owner,
 'preflight preserves pressure, arrival, normal quiet and nonblocking durable snapshot':
     ordered(body(chunks,'void Chunk_Manager::advance_work_snapshots()'),'m_mesh_work_budget.pressure()',
         'm_chunk_arrival.pending()','(busy&&!preflight)','std::chrono::milliseconds(hintedDue?15:50)',
         'std::chrono::milliseconds(250)','enqueue_live_write','{},true,receipt'),
 'single in-flight publication': 'background_.valid()) return false' in h and 'background_pending()' in a,
 'sidecars captured before worker; region bytes copied on worker':ordered(h,'Checkpoint_Sidecar_Capture::capture(working(),regions,limits,','copy_tree(working(),stage','auto publish=','Checkpoint_Sidecar_Capture::materialize','copy_to(stage/','commit_from(stage, true)','publication_lane_.submit','std::async(std::launch::async'),
 'autosave shares the established world write barrier':ordered(s,'const auto procedural_pause','flushOwnedWrites','m_chunk_manager_ptr->save_all(','m_world_session.file().capture_checkpoint','m_world_session.checkpoint().start_background(std::move(regions)'),
 'close joins before releasing world lock':ordered(h,'void close()','wait_background();','publication_lane_.stop();','::close(lock_)'),
 'publication worker starts with successful world open':ordered(h,'bool open(const Path& root)','restore_work(i,p)','publication_lane_.start()'),
 'explicit save waits behind older autosave':ordered(s,('if (mode == Save_Mode::Blocking) m_world_session.checkpoint().wait_background();' if owner else 'if (!m_autosave_capture) m_world_session.checkpoint().wait_background();'),'m_chunk_manager_ptr->save_all('),
 'shutdown drains even after simulation failure':ordered(g,'const bool shutdown_saved = simulation_healthy && save_world();','m_world_session.checkpoint().wait_background();','m_world_session.retire('),
 'diagnostic WAL mode unchanged':('is_world_loaded() && !m_options.diagnostic_wal_enabled' in a and 'if (!enabled) { m_world_identity = 0;' in owner) if owner else 'm_options.diagnostic_wal_enabled) { m_autosave_world_identity=0; return; }' in a,
 'automatic save does not manipulate open panels or carried items':ordered(a,'park_simulation_for_lifecycle()','inventory_panel_open()','has_carried_stack()',('accepted = save_world_impl(Save_Mode::Background)' if owner else 'accepted=save_world()')),
 'autosave CPU capture lends only event pumping to frontend':
     ordered(lifecycle,'m_autosave_capture_lane.submit','std::async(std::launch::async','capture.wait_for','m_window_ptr->poll_events()','capture.get()'),
 'capture future joins on exceptional event pump exit':ordered(lifecycle,'auto capture=','struct Join_Capture','if(future.valid())future.wait();','joinCapture{capture}','capture.wait_for','m_window_ptr->poll_events()'),
 'capture worker initialized before loop and stopped before teardown':ordered(g,'m_autosave_capture_lane.start()','void Game::run()','void Game::shutdown()','m_autosave_capture_lane.stop()','stop_simulation_for_shutdown()'),
 'durable work acknowledges only successfully persisted edit snapshots':
     ordered(body(chunks,'bool Chunk_Manager::save_all('),'needs_work_snapshot()','const bool written','const bool flushed',
            'if (!accepted || !written || !flushed || !registered)','return false;','confirm_work_snapshot()'),
 'immutable overlay leaves working dirty revisions unacknowledged':
     (ordered(body(chunks,'bool Chunk_Manager::save_all('),'capture_pending_checkpoint','overlay->add','*checkpoint_overlay=std::move(overlay)','return true;','const bool written','confirm_work_snapshot()')
      and 'confirm_work_snapshot()' not in body(chunks,'bool Chunk_Manager::save_all(').split('bool accepted = true;')[0]),
 'busy miss retries on bounded cadence, not false publication':
     ordered(payload,'opportunistic_checkpoint()','save_all(','note_checkpoint_busy()','capture_checkpoint','opportunistic?&checkpoint_busy:nullptr','if(checkpoint_busy)')
     and 'max_busy_deferrals=8' in owner and 'busy_retry{200}' in owner and 'region busy; deferred briefly' in a,
 'authored provenance distinct from dirty data':
     'mark_modified() { m_is_modified = true; m_work_snapshot_needed = true;' in chunk and
     'confirm_work_snapshot() noexcept { m_work_snapshot_needed = false; }' in chunk,
 'early acknowledgement requires exact live epoch and durable receipt':
     ('work_snapshot_epoch()==pending.epoch' in body(chunks,'void Chunk_Manager::collect_work_receipts()') and
      'get_instance_id()==pending.instance' in body(chunks,'void Chunk_Manager::collect_work_receipts()') and
      'state==Chunk_IO::Live_Write_State::Durable&&matches' in body(chunks,'void Chunk_Manager::collect_work_receipts()')),
 'dimension switch checked after parking':ordered(a,'park_simulation_for_lifecycle()','m_world_session.transition().pending()',('accepted = save_world_impl(Save_Mode::Background)' if owner else 'accepted=save_world()')),
 'capture pause excluded only from simulation time':(ordered(clock,'const double wall','wall - excluded_pause','static_cast<float>(wall)') and 'm_frame_clock.begin(glfwGetTime(), m_world_session.autosave().take_pause_seconds())' in g) if owner else ordered(g,'const double wall_delta','wall_delta - m_autosave_pause_seconds','raw_frame_delta = static_cast<float>(wall_delta)'),
 'poll completion and retry on failed publication':(ordered(a,'poll_background()','retry scheduled','m_world_session.autosave().publication_failed(now)') and 'm_due = now + retry_delay' in owner) if owner else ordered(a,'poll_background()','retry scheduled','now+std::chrono::seconds(10)'),
 'world identity resets schedule':(ordered(owner,'m_world_identity != world_identity','m_world_identity = world_identity','m_due = now + m_period') and 'm_world_session.autosave().ready(now, m_world_session.generation()' in a) if owner else 'm_autosave_world_identity!=m_world_identity' in a,
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
