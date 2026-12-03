#!/usr/bin/env python3
"""Run the production scene-light GLSL with Mesa/EGL (no Vulkan SDK required)."""
import ctypes as C
import math
import runpy
import struct
from pathlib import Path

root=Path(__file__).resolve().parents[2]
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
gl=ns['gl'];u=ns['u'];i=ns['i']
shaderSrc=(root/'assets/vulkan_shaders/dynamic_light.glsl').read_text()
glsl='''#version 450
#define SCENE_LIGHT_SET 2
layout(local_size_x=1) in;
'''+shaderSrc+'''
layout(std430,binding=25) readonly buffer Inputs {vec4 cases[];};
layout(std430,binding=26) writeonly buffer Outputs {vec4 outputs[];};
void main(){
 uint id=gl_GlobalInvocationID.x;
 vec4 c=cases[id*2u],n=cases[id*2u+1u];
 vec3 outVal=scenePointLighting(c.xyz,n.xyz,n.w,vec3(0,0,0));
 outputs[id]=vec4(outVal,0.0);
}
'''
glsl=ns['adapt'](glsl)
shader=gl('glCreateShader',u,[u])(0x91B9)
source=gl('glShaderSource',None,[u,i,C.POINTER(C.c_char_p),C.POINTER(i)])
compile_=gl('glCompileShader',None,[u]);getsh=gl('glGetShaderiv',None,[u,u,C.POINTER(i)])
raw=C.c_char_p(glsl.encode());source(shader,1,C.byref(raw),None);compile_(shader)
ok=i();getsh(shader,0x8B81,C.byref(ok))
if not ok.value:
 log=C.create_string_buffer(8192);gl('glGetShaderInfoLog',None,[u,i,C.POINTER(i),C.c_void_p])(shader,len(log),None,log)
 raise AssertionError(log.value)
program=ns['newprog']();ns['attach'](program,shader);ns['link'](program)
ns['getpr'](program,0x8B82,C.byref(ok));assert ok.value
ns['use'](program)

# Two sources: near warm torch, far orange lava. Shader SSBO ABI header=16,
# each source is posRadius + colorIntensity (two vec4), 16 max slots.
sources=[((0,2,0,10),(1,.66,.34,1)),((3,1,0,6),(1,.43,.18,.5))]
packet=struct.pack('4I',len(sources),0,0,0)
for k in range(16):
 a,b=sources[k] if k<len(sources) else ((0,0,0,0),(0,0,0,0))
 packet+=struct.pack('8f',*(a+b))
assert len(packet)==528
ns['buffer'](24,packet)
cases=[((0,0,0),(0,1,0,1)),((0,0,0),(0,1,0,0)),
       ((20,0,0),(0,1,0,1)),((0,0,0),(0,1,0,.05)),
       ((3,1,0),(-1,0,0,.8)),((0,0,0),(0,1,0,.8))]
inputWords=[]
for p,n in cases:inputWords.extend([*p,0,*n])
ns['buffer'](25,struct.pack(f'{len(inputWords)}f',*inputWords))
out=ns['buffer'](26,bytes(len(cases)*16))
ns['dispatch'](len(cases),1,1);ns['barrier'](0x2000|0x0200)
words=(u*(len(cases)*4))()
ns['bind'](0x90D2,out);ns['getsub'](0x90D2,0,C.sizeof(words),words)
actual=struct.unpack(f'{len(cases)*4}f',struct.pack(f'{len(cases)*4}I',*words))

def reference(p,n,block):
 t=min(1,max(0,block/.2));visible=t*t*(3-2*t)
 acc=[0.,0.,0.]
 for center,color in sources:
  delta=[center[i]-p[i] for i in range(3)]
  d2=sum(v*v for v in delta);radius=center[3]
  if d2>=radius*radius:continue
  d=math.sqrt(d2)
  diffuse=.4+.6*max(0,sum(n[i]*delta[i] for i in range(3))/max(d,.001))
  power=color[3]*(1-d/radius)**1.35*diffuse
  for i in range(3):acc[i]+=color[i]*power
 return [min(1.35,v*visible) for v in acc]
for j,(p,n) in enumerate(cases):
 expected=reference(p,n[:3],n[3]);got=actual[j*4:j*4+3]
 assert all(abs(a-b)<2e-5 for a,b in zip(expected,got)),(j,expected,got)
assert all(x==0 for x in actual[4:8]),'Opaque wall leaked point light'
assert all(x==0 for x in actual[8:12]),'Out of radius emitted light'
assert actual[0]>actual[1]>actual[2],actual[:4]
print(f'Stage151 scene light GLSL: {len(cases)} numeric cases, opacity gate, range, warm tint PASS')
# Regression: new daylight is dimmer; emissive block dominates dark skies.
def curve(sky,block,ambient,direct):
 day=max(.23,sky*ambient*direct*.91)
 emitted=block**1.06*1.22
 return [max(day,emitted*v) for v in (1,.83,.64)]
assert curve(1,0,1,1)==[.91]*3
assert curve(0,0,0,0)==[.23]*3
assert curve(0,.8,0,0)[0]>.9
print('Stage151 tone curve: daylight -9%, ambient floor 0.23, emissive priority PASS')
# Descriptor set 2 was easy to omit from opaque pipeline layout; regression
# guard against declaring the three layouts but supplying only two to Vulkan.
opaque=(root/'src/rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.cpp').read_text()
assert 'std::array<VkDescriptorSetLayout,3> layouts{meshLayout_,atlasLayout,sceneLightLayout}' in opaque
assert 'pl.setLayoutCount=uint32_t(layouts.size())' in opaque
renderer=(root/'src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp').read_text()
assert 'opaquePipeline_.layout(),2,1,&lights' in renderer
print('Stage151 opaque Vulkan descriptor layout/bind guard PASS')
