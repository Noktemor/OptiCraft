#!/usr/bin/env python3
"""Unified GPU FP32 source/ABI/compute smoke checks (not a Vulkan driver test)."""
from pathlib import Path
import ctypes as C
import re
import subprocess
import tempfile
import sys
root=Path(__file__).resolve().parents[2]
vk=root/'assets/vulkan_shaders'
shaders=sorted(vk.glob('worldgen_*.comp'))
assert shaders
assert not (vk/'worldgen_material_fp32.comp').exists()
for path in shaders+[root/'assets/shaders/worldgen_material.comp']:
    src=path.read_text()
    assert not re.search(r'\b(?:double|dvec[234])\b|(?<=\d)lf\b',src),path
vulk=(root/'src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp').read_text()
assert 'supportsShaderFloat64' not in vulk
assert 'worldgen_material_fp32.comp.spv' not in vulk
assert 'Gpu_Fp32_Material::reconcile(observed,expected)' in vulk
assert 'vkCmdCopyBuffer(cmd_,source.buffer,buffers_[6].buffer(),1,&copy)' in vulk
assert 'const auto source=buffers_[6].buffer()' in vulk
assert 'VK_BUFFER_USAGE_TRANSFER_DST_BIT' in vulk
owned=(root/'src/rendering/vulkan/streaming/OwnedWorldRuntime.h').read_text()
assert 'prep_(manager,*manager.world_generator(),true)' in owned
sys.path.insert(0,str(root/'tools/tests'))
import test_vulkan_stage90_93_climate as gl
for path in shaders:
    raw=path.read_bytes()
    if b'#include "voxel_address.glsl"' in raw:
        raw=raw.replace(b'#include "voxel_address.glsl"',(vk/'voxel_address.glsl').read_bytes())
        raw=raw.replace(b'#extension GL_GOOGLE_include_directive : require',b'')
    raw=re.sub(rb'layout\(push_constant(?:,\s*std430)?\)',b'layout(std140)',raw)
    shader=gl.create(0x91B9)
    source=C.c_char_p(raw)
    gl.source(shader,1,C.byref(source),None)
    gl.compile_(shader)
    ok=gl.i();gl.getsh(shader,0x8B81,C.byref(ok))
    if not ok.value:
        log=C.create_string_buffer(8192);gl.getlog(shader,len(log),None,log)
        raise AssertionError(f'{path.name}: {log.value.decode()}')
old=root/'assets/shaders/worldgen_material.comp'
shader=gl.create(0x91B9);source=C.c_char_p(old.read_bytes());gl.source(shader,1,C.byref(source),None)
gl.compile_(shader);ok=gl.i();gl.getsh(shader,0x8B81,C.byref(ok));assert ok.value,'OpenGL FP32 compute shader invalid'
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'abi'
    subprocess.run(['c++','-std=c++20','-O1','-fsanitize=undefined','-fno-sanitize-recover=all',
        '-Isrc','-Iexternal/opensimplex','tools/tests/test_worldgen_fp32_abi.cpp','-o',str(exe)],check=True,cwd=root)
    subprocess.run([str(exe)],check=True)
print(f'Unified FP32: {len(shaders)} Vulkan worldgen GLSL shaders, OpenGL shader, ABI and CPU reconciliation PASS (Mesa/EGL)')
