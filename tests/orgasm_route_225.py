"""Integration test of the 225 runner using a stand-in process. No GPU timings."""
from pathlib import Path
import json,os,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from run_orgasm_225 import analyze
code=r'''
#include "utils/profiling/Orgasm_Route.h"
#include "utils/profiling/Orgasm_Contact_Trace.h"
#include <filesystem>
#include <fstream>
#include <cassert>
#include <thread>
struct V {float x,y,z;};
struct P {int x,y,z;};
struct World {
    P get_chunk_coords_for_world(int x,int y,int z)const{return {x/32,y/32,z/32};}
};
int main(){
    const char* path=std::getenv("OPTICRAFT_EXIT_REQUEST");
    if(!path){assert(!Orgasm_Trace::Route::enabled());return 0;}
    assert(Orgasm_Trace::Route::enabled());
    assert(std::filesystem::exists("assets/vulkan_shaders/worldgen_overlay.comp.spv"));
    const auto* allow=std::getenv("OPTICRAFT_VULKAN_ALLOW_SOFTWARE");
    const auto* expect=std::getenv("TEST_EXPECT_SOFTWARE");
    assert(bool(allow)==bool(expect));
    if(allow)assert(std::string_view(allow)=="1");
    const bool restore=std::getenv("OPTICRAFT_TEST_OPEN_WORLD");
    namespace fs=std::filesystem;
    fs::path folder="worlds/autotest/.world_tx";
    if(restore){
        std::string line;
        std::ifstream(folder/"current")>>line;
        assert(line=="initial");
    }
    fs::create_directories(folder);
    std::ofstream(folder/"current")<<(restore?"changed":"initial");
    Orgasm_Trace::Route test;
    V feet{},velocity{},size{.6f,1.8f,.6f};
    World world;
    for(int i=0;i<1050;++i){
        Orgasm_Trace::Contact body{feet,size,world};
        test.step(1.f/60,feet,velocity);
        if(i==359)assert(std::abs(feet.x-908.5f)<.01f && velocity.x==300);
        if(i==719)assert(std::abs(feet.x-908.5f)<.01f && velocity.x==-300);
        if(i>=900)assert(feet.x==8.5f && velocity.x==0);
        if(i%60==0)Mesh_Trace::event("oc_host",1024,0,108,10,4096,16000);
        if(restore&&i==200)Mesh_Trace::event("disk_wait",0,0,0,123);
        Mesh_Trace::event("vk_frame",i,1);
        Mesh_Trace::event("oc_vk_memory",i,100,140,-1);
        Mesh_Trace::event("vk_present",i);
    }
    for(int i=0;i<500&&!fs::exists(path);++i)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(fs::exists(path));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    tmp=Path(tmp)
    src=tmp/'test.cpp'
    src.write_text(code)
    exe=src.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-I',root/'src',src,'-o',exe],check=True)
    env={k:v for k,v in os.environ.items() if not k.startswith('OPTICRAFT_')}
    subprocess.run([exe],cwd=tmp,env=env,check=True)
    # Stand-in executable, not a shader execution test. The runner must link
    # the assets beside the executable, not the raw source assets tree.
    shaders=tmp/'assets/vulkan_shaders'
    shaders.mkdir(parents=True)
    (shaders/'worldgen_overlay.comp.spv').write_bytes(b'fixture')
    # The parent environment must not implicitly permit software rendering.
    env['OPTICRAFT_VULKAN_ALLOW_SOFTWARE']='1'
    out=tmp/'runs'
    subprocess.run([sys.executable,'-B',root/'tools/run_orgasm_225.py',exe,out,'--timeout','15'],
                   env=env,stdout=subprocess.PIPE,check=True,timeout=60)
    r=json.loads((out/'comparison.json').read_text())
    assert not r['software_allowed']
    assert (out/'generation/assets').resolve()==tmp/'assets'
    for mode in ['generation','reload','repeat']:
        row=r[mode]
        assert row['disk_reads_observed']==(mode!='generation')
        assert row['deadlines']['entries']==113
        assert row['deadlines']['collision']['unresolved']==113
        assert row['substeps']==720
    raw=(out/'repeat/game.log').read_text()
    merged=tmp/'merged.log'
    merged.write_text(raw.replace('MESHTRACE ', '[FPSCOUNTER] status     MESHTRACE '))
    assert analyze(merged)==analyze(out/'repeat/game.log')
    for marker in ['oc_turn','oc_stop','org_body','vk_present','oc_host','oc_vk_memory']:
        broken=tmp/'broken.log'
        broken.write_text(raw.replace(' '+marker+' ',' skipped '))
        try:analyze(broken)
        except ValueError:pass
        else:raise AssertionError(marker)
    soft=tmp/'software-runs'
    env['TEST_EXPECT_SOFTWARE']='1'
    subprocess.run([sys.executable,'-B',root/'tools/run_orgasm_225.py',exe,soft,'--software','--timeout','15'],
                   env=env,stdout=subprocess.PIPE,check=True,timeout=60)
    assert json.loads((soft/'comparison.json').read_text())['software_allowed']
    bad=subprocess.run([sys.executable,'-B',root/'tools/run_orgasm_225.py',exe,tmp/'bad','--assets',root/'assets'],
                       env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    assert bad.returncode==2 and b'compiled Vulkan shaders' in bad.stderr
    assert not (tmp/'bad').exists()
    stop=tmp/'early-exit'
    stop.write_text('#!/bin/sh\nexit 1\n')
    stop.chmod(0o755)
    failure=tmp/'failure-run'
    failed=subprocess.run([sys.executable,'-B',root/'tools/run_orgasm_225.py',stop,failure,'--timeout','5'],
                          env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    assert failed.returncode!=0 and not (failure/'comparison.json').exists()
    diagnostic=json.loads((failure/'failure.json').read_text())
    assert diagnostic['phase']=='generation' and not diagnostic['completed']
    print('225 harness only: 3 sessions, separate checkpoints, reversal, 113 entries, invalid traces rejected')
