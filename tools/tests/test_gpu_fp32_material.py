#!/usr/bin/env python3
"""Stage 211: verify the FP32 material ABI and fail-closed CPU parity bridge.
This is a source/CPU contract test, NOT a real shader/Vulkan driver run.
"""
from pathlib import Path
import subprocess
import tempfile
import re
root=Path(__file__).resolve().parents[2]
shader=(root/'assets/vulkan_shaders/worldgen_material_fp32.comp').read_text()
assert not re.search(r'\b(?:double|dvec[234])\b|\b\d+\.\d+lf\b',shader)
for fragment in (
    'vec4 gradients[2048]', 'vec4 delta', 'int exact_height_floor',
    'return isnan(value) || isinf(value)',
    '0.008', '0.03125', 'uCertify', '0xffffu',
    'shared uint laneMaterial[64]',
):
    assert fragment in shader, fragment
legacy=(root/'assets/vulkan_shaders/worldgen_material.comp').read_text()
assert 'dvec3' in legacy and 'double' in legacy
runtime=(root/'src/rendering/vulkan/VulkanMaterialWorldgen.cpp').read_text()
for frag in ('worldgen_material_fp32.comp.spv','Gpu_Fp32_Material::encode',
             'Gpu_Fp32_Material::reconcile', 'VK_ACCESS_HOST_WRITE_BIT',
             'fp32References.size()!=count_', 'vkGetFenceStatus'):
    assert frag in runtime,frag
producer=(root/'src/rendering/vulkan/OwnedColumnProducer.h').read_text()
assert 'poll_base_certificate(certs,batch_->fp32References)' in producer
world=(root/'src/world/generation/World_Generator.cpp').read_text()
assert world.count('generate_prepared_chunk(prepared,')>=2
renderer=(root/'src/rendering/vulkan/VulkanLiveWorldRenderer.cpp').read_text()
assert '!runtime_->supportsShaderFloat64() || !manager.world_generator()' not in renderer
with tempfile.TemporaryDirectory() as d:
    binary=Path(d)/'gpu_fp32_material_contract'
    subprocess.run(['g++','-std=c++20','-O1','-Wall','-Wextra','-Werror',
                    '-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-Isrc','tools/tests/gpu_fp32_material_contract.cpp','-o',str(binary)],
                   cwd=root,check=True)
    subprocess.run([str(binary)],check=True)
print('Stage211: FP32 GLSL source/CPU buffer layout, per-word oracle, producer gating PASS')
