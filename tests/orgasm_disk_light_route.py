"""Run finish_arrival with scripted proof outcomes and check the trace report."""
from pathlib import Path
import os, subprocess, tempfile, runpy
root=Path(__file__).resolve().parents[1]
summarize=runpy.run_path(str(root/'tools/orgasm_disk_report.py'))['summarize']
src=(root/'src/world/lighting/Light_System.cpp').read_text()
a=src.index('bool Light_System::finish_arrival(')
method=src[a:src.index('\n}',a)+2]
header=(root/'src/world/chunks/Chunk.h').read_text()
methods=header[header.index('    void trace_disk_channels'):header.index('    bool has_resolved_light_candidate')]
code=r'''
#include "utils/profiling/Mesh_Trace.h"
#include <array>
#include <utility>
#include <cassert>
#define OC_ZONE(x)
namespace glm {struct ivec3{int x,y,z;};}
namespace Config {constexpr int chunk_height=32;}
struct Chunk{
    uint8_t m_disk_trace_channels=0;
'''+methods+r'''
    bool b=true,s=true;
    bool has_resolved_light_candidate(){return b;}
    bool has_resolved_sky_candidate(){return s;}
    void mark_light_dirty(){}
    int get_light_grid(){return 0;}
};
struct Gen{bool has_sky_light=true;Gen get_dimension(){return *this;}};
struct Owner{
    Gen gen;
    Gen* m_world_generator=&gen;
    Chunk* get_chunk(int,int,int){return nullptr;}
    bool m_vulkan_primary=true;
    bool capture_active(){return false;}
};
namespace Chunk_Sky_Light{
    glm::ivec3 offsets[6]{};
    void solve(Chunk&,auto&,int,int,int,auto&){}
    bool can_light_neighbor(Chunk&,Chunk&,int,int){return false;}
}
struct Optics{int data(){return 0;}};
struct Light_System{
    Owner owner;
    bool accept_b=true,accept_s=true;
    void install_saved_roofs(Chunk&){}
    bool adopt_resolved_arrival(Chunk& c){return c.b&&accept_b;}
    bool adopt_resolved_sky_arrival(Chunk& c){return c.s&&accept_s&&owner.gen.has_sky_light;}
    void note_light_checkpoint(glm::ivec3){}
    void init_chunk_sky_light(Chunk&,Gen&,bool){}
    Optics sky_optics(){return {};}
    struct Seams{void insert(glm::ivec3){}} m_pending_sky_seams;
    bool light_face_nonzero(int,int){return false;}
    bool finish_arrival(Chunk&,glm::ivec3);
};
'''+method+r'''
int main(){
    Light_System l;
    Chunk c;
    c.trace_disk_channels(true,true);
    assert(l.finish_arrival(c,{}));
    assert(l.finish_arrival(c,{})); // same arrival retry cannot count twice
    c.trace_disk_channels(true,true);
    l.accept_b=false;c.s=false;
    assert(!l.finish_arrival(c,{}));
    c.trace_disk_channels(false,false);
    c.b=false;l.owner.gen.has_sky_light=false;
    assert(!l.finish_arrival(c,{}));
    Mesh_Trace::event("disk_batch",8,3000000,1);
    Mesh_Trace::event("disk_batch",4,9000000,-1);
    Mesh_Trace::event("disk_wait",0,0,0,1000000);
    Mesh_Trace::event("disk_wait",0,0,0,2000000);
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'light.cpp'
    p.write_text(code)
    exe=p.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-I',root/'src',p,'-o',exe],check=True)
    env=os.environ.copy()
    env.pop('OPTICRAFT_MESH_TRACE',None)
    assert not subprocess.run([exe],env=env,check=True,capture_output=True).stderr
    env['OPTICRAFT_MESH_TRACE']='1'
    log=subprocess.run([exe],env=env,check=True,text=True,capture_output=True).stderr
    r=summarize(log.splitlines())
    t=r['timing']
    assert t['disk_light_owner']['samples']==3
    assert t['disk_wait']['p50_ms']==1 and t['disk_wait']['p95_ms']==2
    assert t['disk_batch']['max_ms']==3 and r['failed_batches']==1 and r['missing_stages']==1
    assert t['owner_all_restored']['samples']==1 and t['owner_fallback']['samples']==2
    assert r['channels']['sky']['accepted_percent']==50
    b,s=r['channels']['block'],r['channels']['sky']
    assert b['required']==3 and b['accepted']==1 and b['rejected_by_owner']==1 and b['missing']==1
    assert s['required']==2 and s['accepted']==1 and s['discarded_before_owner']==1
    print('owner light decisions, one-shot marker, no-sky dimension and trace statistics OK')
