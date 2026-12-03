#!/usr/bin/env python3
"""Stage154 renderer regression: real Mesa fullscreen vignette and GPU waterfall skirt.

Runs adapted GLSL on llvmpipe/EGL, not a hardware Vulkan end-to-end test.
"""
import ctypes as C
import struct
import runpy
from pathlib import Path
R=Path(__file__).resolve().parents[2]
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage153_fluid_uv.py')))
shader=ns['ns']['shader'];G=ns['G'];U=ns['U'];I=ns['I']
newprog=ns['newprog'];attach=ns['attach'];link=ns['link'];use=ns['use'];getpr=ns['getpr']
create=lambda name,ret,args:G(name,ret,args)

# Vignette shader actually darkens a previously cleared background using alpha blending.
program=newprog()
attach(program,shader(R/'assets/vulkan_shaders/vignette.vert'))
attach(program,shader(R/'assets/vulkan_shaders/vignette.frag'))
link(program);ok=I();getpr(program,0x8B82,C.byref(ok));assert ok.value,'full screen vignette GLSL failed link'
tex=U();create('glGenTextures',None,[I,C.POINTER(U)])(1,C.byref(tex))
create('glBindTexture',None,[U,U])(0x0DE1,tex)
create('glTexImage2D',None,[U,I,I,I,I,I,U,U,C.c_void_p])(0x0DE1,0,0x8058,128,128,0,0x1908,0x1401,None)
fb=U();create('glGenFramebuffers',None,[I,C.POINTER(U)])(1,C.byref(fb))
create('glBindFramebuffer',None,[U,U])(0x8D40,fb)
create('glFramebufferTexture2D',None,[U,U,U,U,I])(0x8D40,0x8CE0,0x0DE1,tex,0)
assert create('glCheckFramebufferStatus',U,[U])(0x8D40)==0x8CD5
create('glViewport',None,[I,I,I,I])(0,0,128,128)
create('glClearColor',None,[C.c_float]*4)(0.8,0.8,0.8,1.0)
create('glClear',None,[U])(0x4000)
create('glDisable',None,[U])(0x0B71) # no depth
create('glEnable',None,[U])(0x0BE2) # alpha blend
create('glBlendFunc',None,[U,U])(0x0302,0x0303) # src-alpha over
# Vulkan push constants are represented as UBO binding 0 in the Mesa adapter.
ubo=U();create('glGenBuffers',None,[I,C.POINTER(U)])(1,C.byref(ubo))
create('glBindBuffer',None,[U,U])(0x8A11,ubo)
strength=(C.c_float*4)(0.55,0.0,0.0,0.0)
create('glBufferData',None,[U,C.c_ssize_t,C.c_void_p,U])(0x8A11,C.sizeof(strength),strength,0x88E8)
create('glBindBufferBase',None,[U,U,U])(0x8A11,0,ubo)
use(program)
create('glDrawArrays',None,[U,I,I])(0x0004,0,3)
create('glFinish',None,[])()
read=create('glReadPixels',None,[I,I,I,I,U,U,C.c_void_p])
def sample(x,y):
    data=(C.c_ubyte*4)();read(x,y,1,1,0x1908,0x1401,data)
    return tuple(data)
center=sample(64,64);edge=sample(2,64);corner=sample(2,2)
assert 200 <= center[0]<=206,(center,edge,corner)
assert 0 < corner[0] < edge[0] < center[0],(center,edge,corner)
assert (center[0]-corner[0]) >= 80,(center,corner)
print('Stage154 vignette: full-screen triangle, sky-color target, center/edge/corner',center,edge,corner,'PASS')

# Waterfall: source water at Y=10, flowing lower water at adjacent Y=9.
# The new 32-byte record must encode a skirt depth in spare shape bits.
idx=ns['idx'];place=ns['place']
raw=ns['ns']['fixture'](2)
raw[0]=[[0]*16384 for _ in range(3)]
raw[1]=[[0]*8192 for _ in range(3)]
place(raw,10,10,10,4,0)
place(raw,11,9,10,4,4)
records=ns['ns']['run'](raw,True,0,True)
side=next(q for q in records if q[1]==4 and q[2]==idx(10,10,10) and (q[3]&15)==0)
lo,hi=side[4],side[5]
d0=(lo>>21)&2047;d1=(hi>>21)&2047
assert 800<d0<1600 and 800<d1<1600,side
assert (lo&0x1fffff)==0 and (hi&0x1fffff)==(64|(64<<7)|(64<<14))
# Real GPU vertex shader must lower the bottom edge, not simply pack metadata.
ns['ns']['buffer'](0,ns['view'](),0x8A11)
ns['ns']['buffer'](2,struct.pack('4I20i',*([0]*8),*([-1]*16)))
mat=[0]*20;mat[4*4:4*4+4]=[0,0,0,8|256]
ns['ns']['buffer'](3,struct.pack('20I',*mat))
ns['ns']['buffer'](7,struct.pack('8I',*side))
ns['ns']['buffer'](9,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6)
ns['ns']['buffer'](10,bytes(32768));ns['ns']['buffer'](24,bytes(24))
program=ns['vertex_program']('voxel_misc.vert',b'texCoord')
vs=ns['read_verts'](program,1)[0]
ybottom=min(v[1] for v in vs)
assert abs(ybottom-(10-d0/2047))<0.002,(ybottom,d0,d1)
# Quantized lower edge is within 1/2047 of the lower water's exact surface.
assert abs(ybottom-(9+(8-4)/9))<0.003,ybottom
print('Stage154 waterfall: real compute quad + real vertex, skirt depth',d0,d1,'world bottom',ybottom,'PASS')

# Assert production attachment point: world/sky, alpha then vignette then HUD.
src=(R/'src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp').read_text()
assert src.index('if(drawWorld)vignettePipeline_.draw(frame,vignetteStrength)') < src.index('uiPipeline_.draw(frame,ui,atlasSet_)')
assert src.index('miscPipeline_.recordDraws(frame.cmd,meshing_.miscSet()',src.index('if(drawWorld){entityPipeline_')) < src.index('if(drawWorld)vignettePipeline_.draw(frame,vignetteStrength)')
assert 'vignettePipeline_.recreate(frame.renderPass' in src and 'vignettePipeline_.initialize(' in src
cmake=(R/'CMakeLists.txt').read_text()
assert 'vignette.vert vignette.frag' in cmake and 'VulkanVignettePipeline.cpp' in cmake
print('Stage154 integration: Vignette created, rebuilt on swapchain, drawn between alpha and HUD PASS')
