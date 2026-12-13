#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
h=(root/'src/world/chunks/Chunk_Manager.h').read_text()
c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
def body(signature):
    i=c.index(signature);return c[i:c.index('\n}',i)+2]
getter=h[h.index('Gpu_World_Streaming::Window gpu_world_window()'):];getter=getter[:getter.index('}')]
update=body('void Chunk_Manager::update_player_position(')
checks={
 'foreign getter reads published tuple only':'m_gpu_world_window_view.read()' in getter and 'm_player_chunk' not in getter,
 'foreign radius getter reads snapshot':'gpu_generation_cpu_radius() const noexcept { return m_gpu_world_window_view.read().cpu_radius; }' in h,
 'constructor publishes before workers':'m_gpu_world_window_view.publish(gpu_world_window_owner());\n    start_workers();' in body('Chunk_Manager::Chunk_Manager('),
 'horizontal config preserves published center':'publish_settings(gpu_world_window_owner())' in body('void Chunk_Manager::set_load_radius('),
 'vertical config preserves published center':'publish_settings(gpu_world_window_owner())' in body('void Chunk_Manager::set_vertical_radius('),
 'CPU config preserves published center':'publish_settings(gpu_world_window_owner())' in body('void Chunk_Manager::set_gpu_generation_cpu_radius('),
 'producer lifecycle does not mutate radius':'m_gpu_generation_cpu_radius=' not in body('void Chunk_Manager::drain_gpu_generation_stop(') and 'm_gpu_generation_producer=update.session' in body('void Chunk_Manager::drain_gpu_generation_stop('),
 'new center published before owner claim/promotion work':'m_player_chunk_y = player_cy;\n    m_gpu_world_window_view.publish(gpu_world_window_owner());\n    prune_gpu_generation_claims();' in update,
 'unchanged update does not lock window publisher':update.count('m_gpu_world_window_view.publish(')==1,
 'clear invalidates published center':'m_player_chunk_y = 0;\n    m_gpu_world_window_view.publish(gpu_world_window_owner());' in body('void Chunk_Manager::clear('),
 'owner hot path uses local window without snapshot locks':'gpu_world_window()' not in c and c.count('gpu_world_window_owner()')>=5,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'{sum(checks.values())}/{len(checks)}');sys.exit(not all(checks.values()))
