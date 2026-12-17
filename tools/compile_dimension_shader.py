#!/usr/bin/env python3
"""Bound glslang memory and apply FP32 NoContraction without precise propagation.

Glslang's interprocedural precise propagation grows exponentially on this kernel.
Decorating all FP arithmetic after compilation gives the required rounding contract
without that compiler pass. Validate the final module before installing it.
"""
import pathlib,re,subprocess,sys,tempfile
try:
 import resource
except ImportError:
 resource=None
compiler,source,output=sys.argv[1:]
def limits():resource.setrlimit(resource.RLIMIT_AS,(1024**3,1024**3))
with tempfile.TemporaryDirectory() as tmp:
 p=pathlib.Path(tmp);src=p/'dimension.comp';binary=p/'dimension.spv';asm=p/'dimension.spvasm'
 src.write_text(pathlib.Path(source).read_text().replace('precise ',''))
 subprocess.run([compiler,'-V','--target-env','vulkan1.2',str(src),'-o',str(binary)],check=True,timeout=30,preexec_fn=limits if resource is not None else None)
 text=subprocess.check_output(['spirv-dis',str(binary)],text=True)
 ids=re.findall(r'^\s*(%\S+) = Op(?:FAdd|FSub|FMul|FDiv|FRem|FMod|VectorTimesScalar|MatrixTimesScalar|VectorTimesMatrix|MatrixTimesVector|MatrixTimesMatrix|OuterProduct|Dot)\b',text,re.M)
 position=text.index(' = OpTypeVoid');position=text.rfind('\n',0,position)+1
 text=text[:position]+''.join('               OpDecorate '+v+' NoContraction\n' for v in ids)+text[position:]
 asm.write_text(text)
 subprocess.run(['spirv-as','--target-env','vulkan1.2',str(asm),'-o',str(binary)],check=True,timeout=30)
 subprocess.run(['spirv-val','--target-env','vulkan1.2',str(binary)],check=True,timeout=30)
 pathlib.Path(output).write_bytes(binary.read_bytes())
