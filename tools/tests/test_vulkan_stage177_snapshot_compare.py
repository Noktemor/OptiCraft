#!/usr/bin/env python3
"""Stage177 actual GPU compare shader (Mesa/EGL), exact block+metadata differences."""
import ctypes as C
import random
import struct
from pathlib import Path
import test_vulkan_stage90_93_climate as gl

program=gl.program('worldgen_village_snapshot_compare.comp',b'')
TARGET=0x90D2
get=gl.gl('glGetBufferSubData',None,[gl.u,gl.ssize,gl.ssize,C.c_void_p])
remove=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])

def trial(changes):
    rng=random.Random(169)
    source=[rng.getrandbits(32) for _ in range(24576)]
    target=source.copy()
    for word in changes: target[word]^=0x12345
    buffers=[gl.buffer(0,struct.pack('<24576I',*source)),
             gl.buffer(1,struct.pack('<24576I',*target)),
             gl.buffer(2,struct.pack('<4I',0,0xffffffff,0,0))]
    gl.use(program)
    gl.dispatch(96,1,1)
    gl.barrier(0x2000|0x0200)
    gl.bind(TARGET,buffers[2])
    data=C.create_string_buffer(16)
    get(TARGET,0,16,data)
    actual=struct.unpack('<4I',data.raw)
    expected=(len(changes),min(changes,default=0xffffffff),
              sum(w<16384 for w in changes),sum(w>=16384 for w in changes))
    assert actual==expected,(actual,expected)
    assert gl.err()==0
    for b in buffers:remove(1,C.byref(b))
    print('Stage177 comparison:',len(changes),'different words; first',expected[1],'PASS')

for changes in ((),(0,),(16383,),(16384,),(24575,),(0,16383,16384,24575),tuple(range(0,24576,127))):
    trial(changes)
print('Stage177: exact GPU snapshot parity shader PASS')
