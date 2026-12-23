"""Exercise the trace writers and report parser without requiring a Vulkan device."""
from pathlib import Path
import os,runpy,subprocess,tempfile,sys
root=Path(__file__).resolve().parents[1]
report=runpy.run_path(str(root/'tools/orgasm_pressure_report.py'))['report']
code=r'''
#include "utils/profiling/Orgasm_Memory_Trace.h"
#include "rendering/vulkan/core/DeviceMemoryUsage.h"
int main(){
    OptiCraft::Vulkan::DeviceMemoryUsage m;
    m.heaps[0]={100,200,140,true};
    m.heaps[1]={70,400,250,false};
    m.count=2;
    Orgasm_Trace::gpu(0,m);
    Orgasm_Trace::gpu(1,m);
    m.driverBudget=true;
    m.heaps[0].tracked=110;
    Orgasm_Trace::gpu(2,m);
    Orgasm_Trace::host(2,27,14,256,16384);
    Orgasm_Trace::host(0,108,13,4096,16384);
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'trace.cpp'
    p.write_text(code)
    exe=p.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-O2','-std=c++20','-I',root/'src',p,'-o',exe],check=True)
    env=os.environ.copy()
    env.pop('OPTICRAFT_MESH_TRACE',None)
    assert not subprocess.run([exe],env=env,capture_output=True,check=True).stderr
    env['OPTICRAFT_MESH_TRACE']='1'
    raw=subprocess.run([exe],env=env,capture_output=True,check=True,text=True).stderr.splitlines()
    assert report(raw[:1])['vk_local_driver_estimate_peak_bytes'] is None
    t=0
    for i in range(101):
        t+=(10 if i<99 else 35)*1000000
        raw.append(f'MESHTRACE {t} vk_present {i} 0 0 0 0 0')
    raw+=['MESHTRACE 2000000000 vk_frame 102 0 0 0 0 0','MESHTRACE 3000000000 vk_present 103 0 0 0 0 0']
    r=report(raw)
    assert r['intervals']==100 and r['present_interval_ms']['p99']==35
    assert r['present_interval_ms']['p95']==10
    assert r['pressure_samples']==[1,0,1,0] and r['available_min_bytes']==256
    assert r['vk_local_tracked_peak_bytes']==110 and r['vk_all_tracked_peak_bytes']==180
    assert r['gpu_samples']==2 and r['vk_local_driver_estimate_peak_bytes']==140
    if sys.platform.startswith('linux'):
        assert r['rss_peak_bytes']>0
    print('RSS, local and nonlocal heaps, pressure, menu gap and p99 OK')
