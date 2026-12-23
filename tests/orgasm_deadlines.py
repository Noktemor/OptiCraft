"""Exercise the production contact sensor and deterministic Vulkan trace timelines."""
import os, runpy, subprocess, tempfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
report=runpy.run_path(str(root/'tools/orgasm_deadlines.py'))['report']
code=r'''
#include "utils/profiling/Orgasm_Contact_Trace.h"
struct V{float x,y,z;};
struct P{int x,y,z;};
struct World{
    P get_chunk_coords_for_world(int x,int y,int z)const{
        auto div=[](int i){return int(std::floor(double(i)/32));};
        return {div(x),div(y),div(z)};
    }
};
int main(){
    const World world;
    V p{10,10,10},s{.6f,1.8f,.6f};
    {const Orgasm_Trace::Contact sensor{p,s,world};p={-32,31,-32};}
    {const Orgasm_Trace::Contact sensor{p,s,world};}
    {const Orgasm_Trace::Contact sensor{p,s,world};p.y=-300;}
    {const Orgasm_Trace::Contact sensor{p,s,world};p={.3f,32,31.7f};}
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'contact.cpp'
    p.write_text(code)
    exe=p.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-I',root/'src',p,'-o',exe],check=True)
    env=os.environ.copy()
    env.pop('OPTICRAFT_MESH_TRACE',None)
    assert not subprocess.run([exe],env=env,capture_output=True,check=True).stderr
    env['OPTICRAFT_MESH_TRACE']='1'
    raw=subprocess.run([exe],env=env,capture_output=True,check=True,text=True).stderr.splitlines()
    assert raw[0].endswith('org_body -2 0 -2 -1 1 -1')
    assert raw[-1].endswith('org_body 0 1 0 0 1 0')
    r=report(raw)
    assert r['mesh'] is None
    assert r['entries']==9 and r['ticks']==4

def ev(ms,name,*v):
    return 'MESHTRACE '+str(round(ms*1e6))+' org_'+name+' '+' '.join(map(str,(*v,*([0]*(6-len(v))))))
a=(1,0,0)
b=(2,0,0)
log=[ev(0,'light',*a),ev(1,'ready',*a,1),ev(2,'vk_mesh',*a,0,4),
     ev(5,'body',*a,*a),ev(6,'body',*a,*b),ev(7,'block',*b,1),ev(7,'block',*b,4),ev(7,'block',*b,5),ev(7,'block',*b,6),ev(7,'block',*b,7),
     ev(8,'light',*b),ev(9,'ready',*b,0),ev(10,'body',*b,*b),
     ev(11,'drop',*a),ev(12,'vk_drop',*a),ev(14,'body',*a,*a),
     ev(15,'light',*a),ev(16,'ready',*a,1),ev(17,'vk_mesh',*a,0,0),
     ev(18,'reset'),ev(19,'body',*a,*a),ev(20,'outside'),ev(21,'ready',*a,1)]
r=report(reversed(log))
assert r['entries']==4 and r['blocked_checks']['airfoil']==1
assert all(r['blocked_checks'][k]==1 for k in ('horizontal','step','flight','stand'))
assert r['collision']['late']==2 and r['collision']['unresolved']==1
assert r['mesh']['required']==3 and r['mesh']['on_time']==1 and r['mesh']['late']==1
assert r['zero_face_results']==1 and r['air_at_arrival']==1
assert r['first_misses'][1]['lead_ms']==dict(collision=-2,light=-1,mesh=-3)
# Synthetic 300 blocks/s, 60 simulation samples/s. Delay every fifth mesh by 2 ms.
log=[]
for i in range(100):
    x=i*5
    p=(x//32,0,0)
    t=i*1000/60
    if i==0 or (x-5)//32!=x//32:
        log.extend([ev(t-10,'light',*p),ev(t-6,'ready',*p,1),
                    ev(t+(2 if p[0]%5==0 else -4),'vk_mesh',*p,0,1)])
    log.append(ev(t,'body',*p,*p))
r=report(log)
assert r['entries']==16 and r['mesh']['late']==4
assert r['collision']['lead_p5_ms']==6 and r['light']['lead_p50_ms']==10
assert r['mesh']['lead_p5_ms']==-2 and r['mesh']['lead_p50_ms']==4
print('contact bounds, re-entry, stale mesh, reset and 4/16 injected late meshes OK')
