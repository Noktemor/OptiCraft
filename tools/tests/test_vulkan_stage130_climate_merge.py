#!/usr/bin/env python3
"""Actual merge and Base shader bodies via Mesa/EGL, including threshold edges.
Vulkan allocation/order are tested separately by test_vulkan_stage5_mock.cpp.
"""
import ctypes as C
import math, random, re, struct
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
merge=gl.program('worldgen_layer_merge.comp',b'uniform uint count;')
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
code=(ROOT/'assets/vulkan_shaders/worldgen_material.comp').read_bytes()
code=re.sub(rb'layout\(push_constant, std430\) uniform Params \{.*?\};',b'uniform int uChunkX,uChunkZ,uChunkCount,uWorldMinY,uWorldMaxY; uniform uint uBlocks[10]; uniform uint uCertify; uniform uint uWorldSeed; uniform uint uGenerationAlgorithm;',code,flags=re.S)
sh=gl.create(0x91B9);src=C.c_char_p(code);gl.source(sh,1,C.byref(src),None);gl.compile_(sh);ok=gl.i();gl.getsh(sh,0x8B81,C.byref(ok));assert ok.value
base=gl.newprog();gl.attach(base,sh);gl.link(base);gl.getpr(base,0x8B82,C.byref(ok));assert ok.value

def read(b,n):
    a=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,a);assert gl.err()==0;return a.raw

def bind(slot,b):gl.bbase(0x90D2,slot,b)
def words(values):return struct.pack('<'+'I'*len(values),*(v&0xffffffff for v in values))
def cols(values):
    data=[]
    for item in values:
        h,b,p=item[:3]
        exact=int(math.floor(h)) if len(item)==3 else item[3]
        data.append(struct.pack('<fiII',h,exact,b,p))
    return b''.join(data)
def layerbytes(values):return b''.join(struct.pack('<fIII',h,b,p,0) for h,b,p in values)
def f32(x):return struct.unpack('<f',struct.pack('<f',x))[0]
def compatible(a,b):
    a,b=f32(a),f32(b)
    if not math.isfinite(a) or not math.isfinite(b) or abs(a)>1e8 or abs(b)>1e8:return False
    if a==b:return True
    f=a-math.floor(a)
    return abs(a-b)<=0.0005 and math.floor(a)==math.floor(b) and 0.001<f<1-0.001

def validate_merge(ref,layers,n,layerbuffer=None,runbase=False):
    guard=b'\xa5'*64;rng=random.Random(n);ys=[0,-1,-5,1,2,3,4,5,6][:n]
    refcols=cols((h,b,1) for h,b,_ in ref)
    refwords=ys+[0]*(9-n)+[63,4|(5<<16)]
    for i,(_,_,p) in enumerate(ref):refwords.extend([2147483647 if i%3 else 42,63,64,p])
    refwords.extend(rng.getrandbits(32)&0x55555555 for _ in range(n*2048))
    expected=[];accepted=0
    for (h,b,p),(gh,gb,gp) in zip(ref,layers):
        use=compatible(h,gh) and math.floor(h)==math.floor(f32(gh)) and b==gb and p==gp
        accepted+=use;expected.append((gh if use else h,b,1, int(math.floor(f32(gh))) if use else int(math.floor(h))))
    maxsize=(4107+9*2048)*4
    src=layerbuffer if layerbuffer is not None else gl.buffer(0,layerbytes(layers)+guard)
    bind(0,src)
    bc=gl.buffer(1,refcols+guard);bw=gl.buffer(2,words(refwords)+guard)
    oc=gl.buffer(3,bytes(16384)+guard);ow=gl.buffer(4,b'\xcc'*maxsize+guard);stats=gl.buffer(5,bytes(4)+guard)
    gl.use(merge);u1ui(gl.loc(merge,b'count'),n);gl.dispatch(17,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    assert read(oc,16384+64)==cols(expected)+guard
    assert read(ow,maxsize+64)==words(refwords)+b'\xcc'*(maxsize-len(refwords)*4)+guard
    assert read(stats,68)==words([accepted])+guard
    assert read(bc,16384+64)==refcols+guard and read(bw,len(refwords)*4+64)==words(refwords)+guard
    if layerbuffer is None:assert read(src,16384+64)==layerbytes(layers)+guard
    if runbase:
        tmp=[gl.buffer(0,bytes(2048*4)),gl.buffer(1,bytes(2048*16)),gl.buffer(2,struct.pack('<4f8i',0,0,0,0,0,0,0,0,-1,-1,0,0)),gl.buffer(3,bytes(8*4))]
        def material(c,m):
            bind(4,c);bind(5,m);out=gl.buffer(6,bytes(n*(16384+1)*4)+guard);gl.use(base)
            for k,v in [('uChunkX',-1),('uChunkZ',-8),('uChunkCount',n),('uWorldMinY',-256),('uWorldMaxY',1024)]:gl.set_int(base,k,v)
            gl.u1v(gl.loc(base,b'uBlocks'),10,(gl.u*10)(*range(1,11)));u1ui(gl.loc(base,b'uCertify'),1)
            gl.dispatch(n*512,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
            raw=read(out,n*(16384+1)*4+64);assert raw[-64:]==guard;delete(1,C.byref(out));return raw[:-64]
        assert material(bc,bw)==material(oc,ow)
        for b in tmp:delete(1,C.byref(b))
    for b in [bc,bw,oc,ow,stats]+([src] if layerbuffer is None else []):delete(1,C.byref(b))
    return accepted

if __name__=='__main__':
    ref=[];layers=[]
    for i in range(1024):
        # Straddle floor, 4, 90, 250 depth boundaries, include negatives.
        h=[65.25,65.,65.+1e-10,65.-1e-10,65.75,-32.,-32.25,250.5,90.5,4.5,0.,-1e-10][i%12]
        b=i%39;p=(i%15+1)|((i%9+1)<<16);gh=h;gb=b;gp=p
        mode=i%8
        if mode==1:gh=h+5e-10
        elif mode==2:gh=h-5e-10
        elif mode==3:gh=h+1e-5
        elif mode==4:gb=(b+1)%39
        elif mode==5:gp=p^1
        elif mode==6:gh=float('nan')
        ref.append((h,b,p));layers.append((gh,gb,gp))
    a=validate_merge(ref,layers,3,runbase=True)
    b=validate_merge(ref,ref,9)
    c=validate_merge(ref,[(h,b^1,p) for h,b,p in ref],1,runbase=True)
    assert 0<a<=b<1024 and c==0
    print(f'Climate merge: mixed {a}/1024 accepted, identical-input {b}/1024, none {c}/1024; 131072 exact Base IDs and certificates; masks, flags, header, guards PASS')
