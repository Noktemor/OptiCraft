#!/usr/bin/env python3
"""Source integration contracts for visibility vs authority on the world owner."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
c=(r/'src/world/chunks/Chunk_Manager.cpp').read_text();h=(r/'src/world/chunks/Chunk_Manager.h').read_text()
def body(signature):
 i=c.index(signature);return c[i:c.index('\n}',i)+2]
def order(s,*ks):
 i=-1
 for k in ks:
  i=s.find(k,i+1)
  if i<0:return False
 return True
reg=body('bool Chunk_Manager::register_arrived_chunk(');resume=body('bool Chunk_Manager::resume_chunk_arrival(');stages=c[c.index('void Chunk_Manager::apply_chunk_arrival_stage('):c.index('bool Chunk_Manager::promotion_reserved(')]
checks={
 'reserve authority without publishing epoch':'++m_chunk_set_epoch' not in reg and order(reg,'m_chunks.insert_or_assign','m_chunk_arrival.begin','resume_chunk_arrival'),
 'epoch commit after all nine stages':order(resume,'m_chunk_arrival.resume','return false','++m_chunk_set_epoch'),
 'both pointer lookups gated':c.count('return chunk_visible(cx,cy,cz) ? m_chunks.find(cx, cy, cz) : nullptr;')==2,
 'logical count excludes pending':'m_chunks.size() - size_t(m_chunk_arrival.pending())' in h,
 'logical enumeration excludes pending':'if (m_chunk_arrival.visible(key)) visitor(key)' in h,
 'logical loaded predicate gated':'chunk_visible(cx,cy,cz) && m_chunks.contains' in body('bool Chunk_Manager::is_chunk_loaded('),
 'CPU direct scheduler uses authority':'m_chunks.contains(cx, cy, cz)' in body('void Chunk_Manager::enqueue_chunk_load('),
 'CPU column admission uses authority':'m_chunks.contains(cx, cy, cz)' in body('bool Chunk_Manager::enqueue_chunk_column_load('),
 'GPU promotion admission uses authority':'m_chunks.contains(p.x,p.y,p.z)' in body('bool Chunk_Manager::promotion_eligible('),
 'GPU generation uses authority':'m_chunks.contains(p.x,p.y,p.z)' in body('void Chunk_Manager::pump_gpu_visual_streaming('),
 'Vulkan cold cache filters hidden':order(body('const std::vector<Renderable_Chunk>& Chunk_Manager::get_vulkan_resident_chunks('),'reserve(get_loaded_count())','m_chunk_arrival.visible(key)','push_back'),
 'OpenGL cache counts and filters visible':order(body('std::vector<Renderable_Chunk> Chunk_Manager::get_renderable_chunks('),'m_loaded_cache.size() != get_loaded_count()','reserve(get_loaded_count())','m_chunk_arrival.visible(key)','emplace_back'),
 'private registration target uses raw table':'Chunk* new_chunk = m_chunks.find' in stages,
 'first mesh explicit private target':order(stages,'case 8:','enqueue_mesh_rebuild(position.x,position.y,position.z,false,0,new_chunk)'),
 'first mesh bypass checked against private authority':order(body('void Chunk_Manager::enqueue_mesh_rebuild('),'assert(!arrival_target','arrival_target ? arrival_target : get_chunk'),
 'hopper discovery uses raw voxels':order(body('void Chunk_Manager::set_hopper_chunk_active('),'m_chunks.find(cx,cy,cz)','arrival->get_block'),
 'entity getters filter pending before map lookup':all(order(body(s),'m_chunk_arrival.pending()','return nullptr','m_block_entities.find') for s in ['Block_Entity* Chunk_Manager::get_block_entity(int wx, int wy, int wz) {','const Block_Entity* Chunk_Manager::get_block_entity(']),
 'processing entities skip hidden before ticking':order(body('void Chunk_Manager::update_block_entities('),'m_processing_entities.visit','m_chunk_arrival.contains','Infusion::tick'),
 'hopper ticks only read loaded positions':order(body('void Chunk_Manager::update_hoppers('),'is_chunk_loaded','if(!loaded(p))return nullptr'),
 'fluid seeds not consumed while hidden':order(body('void Chunk_Manager::update_fluids('),'if (m_chunk_arrival.pending()) return','m_fluids.update'),
 'neighbor geometry re-invalidated after delayed completion':order(resume,'++m_chunk_set_epoch','m_chunk_arrival_deferred','neighbor->mark_mesh_dirty'),
 'dirty traversal skips hidden':order(body('void Chunk_Manager::rebuild_dirty_chunks('),'m_chunk_arrival.visible(key)','is_mesh_dirty()'),
 'deferred flag reset on world clear':order(body('void Chunk_Manager::clear('),'m_chunk_arrival.clear()','m_chunk_arrival_deferred = false','m_chunks.clear()'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
