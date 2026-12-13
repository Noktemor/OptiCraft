#!/usr/bin/env python3
"""Extract production method bodies and exercise with fake Vulkan return codes."""
import argparse, os, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--include',action='append',default=[]);p.add_argument('--sanitize',action='store_true');a=p.parse_args()
r=Path(__file__).resolve().parents[1]
def extract(file,signature):
 s=(r/file).read_text();i=s.index(signature);j=s.index('{',i)+1;depth=1
 while depth:
  depth+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
world='src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp';frame='src/rendering/vulkan/core/VulkanFrameRuntime.cpp'
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'device_loss_signal_body.inc').write_text('\n'.join(extract(f,s) for f,s in [(world,'void VulkanMaterialWorldgen::check('),(world,'VkResult VulkanMaterialWorldgen::pollFence('),(world,'VkResult VulkanMaterialWorldgen::submitWork('),(frame,'void VulkanFrameRuntime::check('),(frame,'bool VulkanFrameRuntime::frameSlotReady(')])+'\n')
 cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-g','-pthread','-I'+str(r/'src'),'-I'+str(d),*['-I'+x for x in a.include]]
 if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
 subprocess.run(cmd+[str(r/'tests/device_loss_signal.cpp'),'-o',str(d/'test')],check=True);subprocess.run([str(d/'test')],check=True)
