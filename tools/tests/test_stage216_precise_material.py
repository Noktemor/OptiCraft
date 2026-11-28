#!/usr/bin/env python3
"""Compile the production Vulkan kernel and verify its arithmetic contract."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'material.spv'
    subprocess.run(['glslangValidator', '-V', str(root / 'assets/vulkan_shaders/worldgen_material.comp'), '-o', str(binary)], check=True)
    assembly = subprocess.check_output(['spirv-dis', str(binary)], text=True)
    decorated = set(re.findall(r'OpDecorate (%\S+) NoContraction', assembly))
    function = re.search(r'(%open_simplex3_\S+) = OpFunction ', assembly)
    assert function, 'OpenSimplex function missing'
    body = assembly[function.start():].split('OpFunctionEnd', 1)[0]
    operations = re.findall(r'(%\S+) = OpF(?:Add|Sub|Mul)\b', body)
    assert operations, 'No arithmetic found in OpenSimplex'
    assert set(operations) <= decorated, 'Contractible OpenSimplex arithmetic remains'
print('Stage 216: Vulkan OpenSimplex arithmetic has NoContraction decorations')
