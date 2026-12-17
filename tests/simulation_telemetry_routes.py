#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import sys,zipfile
root=Path(__file__).resolve().parents[1]
z=zipfile.ZipFile(sys.argv[1]) if len(sys.argv)>1 else None
read=lambda p:z.read('OptiCraft/'+p).decode() if z else (root/p).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z')); h=read('src/core/game/Game.h')
def body(a,b):
    i=g.find(a); j=g.find(b,i+len(a)); return g[i:j] if i>=0 and j>i else ''
front=g.split('void Game::run() {',1)[1].split('\n}\n',1)[0]
sim=body('bool Game::advance_gameplay_simulation(','void Game::sample_simulation_telemetry(')
telemetry=body('void Game::sample_simulation_telemetry(','void Game::sync_gameplay_camera(')
checks={
'FPS loop does not access scheduler counters':bool(front) and 'm_tick.' not in front,
'FPS loop does not drain tick timing':bool(front) and 'take_timings' not in front,
'simulation owner has its own meter':'Simulation_Tps_Window m_simulation_tps' in h,
'active step samples before publication':'m_tick.run_frame(step.elapsed);\n    sample_simulation_telemetry();' in sim,
'paused step samples before publication':'m_tick.pause();\n        m_tick.service_ready_events();\n        sample_simulation_telemetry();\n        m_previous_player_pose=current_player_pose();\n        publish_frame_view(step.view);' in sim,
'world lifecycle resets meter':g.count('m_tick.reset();\n    m_simulation_tps.invalidate();')==g.count('m_tick.reset();') and g.count('m_tick.reset();')>0,
'F3 consumes owner TPS':'stats.tps = m_simulation_tps.value();' in g,
'owner drains timing only inside sample':bool(telemetry) and 'm_tick.take_timings()' in telemetry and g.count('m_tick.take_timings()')==1,
'no old frame-counter coupling':'m_tps_tick_mark' not in g+h and 'm_current_tps' not in g+h,
'owner telemetry preserves optional output':'OPTICRAFT_TICK_TELEMETRY' in telemetry and '[TICK_SYSTEM]' in telemetry,
}
for name, ok in checks.items(): print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}'); sys.exit(not all(checks.values()))
