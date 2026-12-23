#!/usr/bin/env python3
"""Compile production frame runtime with fake frame-driver functions. Requires Vulkan and GLFW dev files.
--baseline takes the prior full ZIP, executing the identical common tests against it.
"""
import argparse, os, subprocess, tempfile, zipfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--include',action='append',default=[]);p.add_argument('--library',action='append',default=[]);p.add_argument('--baseline');p.add_argument('--sanitize',action='store_true');a=p.parse_args()
r=Path(__file__).resolve().parents[1];rel='rendering/vulkan/core/VulkanFrameRuntime'
with tempfile.TemporaryDirectory() as d:
    d=Path(d);h=d/(rel+'.h');h.parent.mkdir(parents=True);cpp=d/(rel+'.cpp')
    if a.baseline:
        with zipfile.ZipFile(a.baseline) as z:
            h.write_bytes(z.read('OptiCraft/src/'+rel+'.h'));cpp.write_bytes(z.read('OptiCraft/src/'+rel+'.cpp'))
    else:
        h.write_bytes((r/'src'/ (rel+'.h')).read_bytes());cpp.write_bytes((r/'src'/(rel+'.cpp')).read_bytes())
    # Same temporary header for both translation units; no production test hook.
    h.write_text(h.read_text().replace('private:', 'public:'))
    cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-g','-pthread','-I'+str(d),'-I'+str(r/'src'),*['-I'+x for x in a.include]]
    if not a.baseline:cmd+=['-DFRAME_WATCHDOG','-DFRAME_PRESENT_RETIREMENT','-DFRAME_EARLY_READBACK']
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    cmd += [str(r/'tests/vulkan_frame_submission_failure.cpp'),str(cpp),*['-L'+x for x in a.library],*['-Wl,-rpath,'+x for x in a.library],'-lglfw','-lvulkan','-o',str(d/'test')]
    subprocess.run(cmd,check=True);subprocess.run([str(d/'test')],check=True,timeout=10)
