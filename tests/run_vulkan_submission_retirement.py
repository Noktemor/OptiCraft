#!/usr/bin/env python3
"""Extract production methods; fake driver and virtual clock for lifetime tests."""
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
    d=Path(d)
    # Copy header with only a test-only device setter to exercise the idle barrier.
    # This does not change the production class or link a real Vulkan device.
    test_header=d/'rendering/vulkan/core/VulkanFrameRuntime.h';test_header.parent.mkdir(parents=True)
    h=(r/'src/rendering/vulkan/core/VulkanFrameRuntime.h').read_text()
    test_header.write_text(h.replace('    void waitForIdleForTeardown() noexcept;','    void waitForIdleForTeardown() noexcept;\n    void testSetDevice(VkDevice d) { device_=d; }'))
    (d/'vulkan_submission_retirement_body.inc').write_text('\n'.join(extract(f,s) for f,s in [(world,'VkResult VulkanMaterialWorldgen::pollFence('),(world,'VkResult VulkanMaterialWorldgen::resetFenceForSubmit('),(world,'VkResult VulkanMaterialWorldgen::submitWork('),(world,'void VulkanMaterialWorldgen::retireSubmission('),(frame,'void VulkanFrameRuntime::waitForIdleForTeardown(')])+'\n')
    cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-g','-pthread','-I'+str(d),'-I'+str(r/'src'),*['-I'+x for x in a.include]]
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run(cmd+[str(r/'tests/vulkan_submission_retirement.cpp'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test')],check=True,timeout=10)
