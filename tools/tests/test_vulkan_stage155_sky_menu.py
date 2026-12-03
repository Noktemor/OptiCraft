#!/usr/bin/env python3
"""Stage 155 regressions: actual Mesa/EGL screen-space sky phases + Settings wiring.

No physical Vulkan GPU is available in the test runtime; OpenGL uses the
production GLSL with push constants replaced by a std140 uniform buffer.
"""
import ctypes as C
import runpy
from pathlib import Path
R=Path(__file__).resolve().parents[2]
context=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage154_vignette_water.py')))
shader=context['shader']; G=context['G'];U=context['U'];I=context['I']
newprog=context['newprog'];attach=context['attach'];link=context['link'];use=context['use'];getpr=context['getpr']
create=lambda name,ret,args:G(name,ret,args)
program=newprog();attach(program,shader(R/'assets/vulkan_shaders/vignette.vert'))
attach(program,shader(R/'assets/vulkan_shaders/sky.frag'))
link(program);ok=I();getpr(program,0x8B82,C.byref(ok));assert ok.value
fbo=context['fb'];create('glBindFramebuffer',None,[U,U])(0x8D40,fbo)
create('glViewport',None,[I,I,I,I])(0,0,128,128)
create('glDisable',None,[U])(0x0B71)
create('glEnable',None,[U])(0x0BE2)
create('glBlendFunc',None,[U,U])(0x0302,0x0303)
ubo=U();create('glGenBuffers',None,[I,C.POINTER(U)])(1,C.byref(ubo))
create('glBindBuffer',None,[U,U])(0x8A11,ubo)
create('glBufferData',None,[U,C.c_ssize_t,C.c_void_p,U])(0x8A11,64,None,0x88E8)
create('glBindBufferBase',None,[U,U,U])(0x8A11,0,ubo)
read=create('glReadPixels',None,[I,I,I,I,U,U,C.c_void_p])
def sample(x,y):
    arr=(C.c_ubyte*4)();read(x,y,1,1,0x1908,0x1401,arr);return arr[0],arr[1],arr[2]
def render(sun,moon,phases,extra):
    data=(C.c_float*16)(*(sun+moon+phases+extra))
    create('glBufferSubData',None,[U,C.c_ssize_t,C.c_ssize_t,C.c_void_p])(0x8A11,0,C.sizeof(data),data)
    create('glClearColor',None,[C.c_float]*4)(0.035,0.045,0.08,1.0)
    create('glClear',None,[U])(0x4000)
    use(program);create('glDrawArrays',None,[U,I,I])(0x0004,0,3)
    create('glFinish',None,[])()
    return sample(64,64),sample(124,124),sample(101,64)
no=(0.,0.,0.,0.);on=(0.,0.,0.55,0.55)
day=render(on,no,(1.,0.,0.,0.),no)
assert min(day[0])>140,day
assert max(day[1])<30,day
full=render(no,on,(0.,0.,1.,1.),(0.,0.,0.,0.))
new=render(no,on,(0.,0.,1.,-1.),(0.,0.,0.,0.))
assert sum(full[0])>sum(new[0])+160,(full,new)
eclipse=render(on,no,(1.,1.,0.,0.),no)
assert max(eclipse[0])<20,eclipse
assert sum(eclipse[2])>sum(eclipse[0]),eclipse
print('Stage155 Mesa/EGL: sun, background, full/new moon and eclipse PASS')
settings=(R/'src/core/app/Application.cpp').read_text()
game=(R/'src/core/game/Game.cpp').read_text()
hud=(R/'src/hud/Hud_Screens.cpp').read_text()
mirror=(R/'src/rendering/vulkan/core/VulkanGameMirror.cpp').read_text()
renderer=(R/'src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp').read_text()
assert 'toggle_generation_folder' not in game and 'k_idx_generation' not in settings
assert 'World_Generator>(m_generation_folder' in game or 'm_generation_folder' in game
assert settings.count('w.enabled=!vulkan')==3
assert settings.count('), !vulkan)')>=3
assert 'if (!widget.enabled)' in hud
assert 'setVignetteStrength(strengths' in game
assert 'vignettePipeline_.draw(frame,vignetteStrength)' in renderer
assert 'skyPipeline_.draw(frame,skyBodies)' in renderer
assert renderer.index('skyPipeline_.draw(frame,skyBodies)') < renderer.index('drawOpaque();')
assert 'skyBodies_.phases' in mirror and 'sunDarkness' in mirror
assert 'vulkan && active_dimension=="overworld"' in game
assert 'sun=glm' not in mirror
print('Stage155 integration: classic/islands live switch gone, Vulkan-only controls disabled, sky/vignette wired PASS')
