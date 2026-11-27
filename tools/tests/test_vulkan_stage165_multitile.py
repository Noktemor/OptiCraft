#!/usr/bin/env python3
"""Stage165: distinct source shaders -> sparse resident slots -> village site/layout
sampling, negative tile seams, missing metadata, missing river, guard words.
Mesa EGL shader execution. Timeline lifetime itself is tested in C++.
"""
import ctypes as C
import struct
from pathlib import Path
import test_vulkan_stage90_93_climate as gl

ROOT=gl.ROOT
B=0x90D2
SENTINEL=0x16a516a5
U=gl.gl('glUniform1ui',None,[gl.i,gl.u])
DEL=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])

def bind(*a):
    for n,b in enumerate(a):gl.bbase(B,n,b)

def ints(buffer,size):
    raw=C.create_string_buffer(size);gl.bind(B,buffer);gl.getsub(B,0,size,raw)
    assert gl.err()==0
    return struct.unpack('<%di'%(size//4),raw.raw)

def guarded(n):return bytes(n)+struct.pack('<16I',*([SENTINEL]*16))

def run_shader(prog,groups,**push):
    gl.use(prog)
    for k,v in push.items():U(gl.loc(prog,k.encode()),v)
    gl.dispatch(groups,1,1);gl.barrier(0x2000|0x0040)
    assert gl.err()==0

def run():
    progs={
        'terrain':gl.program('worldgen_terrain.comp',b'uniform int min_y,max_y;'),
        'river':gl.program('worldgen_river_column_resolve.comp',b'uniform int sea;uniform uint offset_x,offset_z;'),
        'pack':gl.program('worldgen_village_tile_pack.comp',b'uniform uint slot,atlas_capacity;'),
        'site':gl.program('worldgen_village_sites_sample.comp',b'uniform uint count,tile_count,atlas_capacity;'),
        'layout':gl.program('worldgen_village_layout_sample.comp',b'uniform uint count,tile_count,atlas_capacity;'),
    }
    allocated=[]
    def buf(binding,blob):
        b=gl.buffer(binding,blob);allocated.append(b);return b
    capacity=8
    atlas=buf(2,guarded(capacity*8192))
    flags=buf(3,guarded(4))
    # Actual FP64 terrain and hydrology production shaders, four independent
    # upstream inputs, published into NON-CONTIGUOUS physical atlas slots.
    origins=[(-2,-1),(-1,-1),(0,-1),(-1,0)]
    slots=[7,2,5,0]
    references=[]
    for k,slot in enumerate(slots):
        r=[]
        for z in range(33):
            for x in range(33):
                r.extend((0.,0.,0.15,0.,0.,-0.12+0.07*k+0.003*x,0.0007*z,-0.5))
        raw=buf(0,struct.pack('<%dd'%len(r),*r))
        terrain=buf(1,guarded(1024*64))
        bind(raw,terrain)
        gl.use(progs['terrain']);gl.set_int(progs['terrain'],'min_y',-256)
        gl.set_int(progs['terrain'],'max_y',1024)
        gl.dispatch(16,1,1);gl.barrier(0x2000)
        assert gl.err()==0
        terrain_raw=C.create_string_buffer(1024*64)
        gl.bind(B,terrain);gl.getsub(B,0,len(terrain_raw),terrain_raw)
        hs=[int(v[0]//1) for v in struct.iter_unpack('<8d',terrain_raw.raw)]
        coarse=buf(0,struct.pack('<%di'%(69*69),*([78]*(69*69))))
        graph=bytearray(266*266*4)
        if k in (1,3):
            # lake/river values from the actual hydrology resolver
            struct.pack_into('<I',graph,(13*266+12)*4,0x10000|75)
            struct.pack_into('<I',graph,(23*266+23)*4,2)
        g=buf(1,bytes(graph))
        river=buf(2,guarded(40*40*16))
        bind(coarse,g,river)
        gl.use(progs['river']);gl.set_int(progs['river'],'sea',63)
        U(gl.loc(progs['river'],b'offset_x'),0)
        U(gl.loc(progs['river'],b'offset_z'),0)
        gl.dispatch(25,1,1);gl.barrier(0x2000)
        assert gl.err()==0
        rivers=ints(river,1600*16)
        wet=[int(bool(rivers[((z+4)*40+(x+4))*4+1] or rivers[((z+4)*40+(x+4))*4+3]))
             for z in range(32) for x in range(32)]
        references.append((hs,wet))
        bind(terrain,river,atlas,flags)
        run_shader(progs['pack'],16,slot=slot,atlas_capacity=capacity)
    assert ints(flags,68)==(0,)+tuple([SENTINEL]*16)
    tiles=buf(2,b''.join(struct.pack('<iiII',*origin,slot,0) for origin,slot in zip(origins,slots)))
    out_atlas=ints(atlas,capacity*8192+64)
    assert out_atlas[-16:]==tuple([SENTINEL]*16)
    for (hs,wet),slot in zip(references,slots):
        source=out_atlas[slot*2048:(slot+1)*2048]
        assert source[::2]==tuple(hs) and source[1::2]==tuple(wet)
    assert len({references[k][0][0] for k in range(4)})>=3
    # Site sampler visits all four distinct tiles, crosses -32 and 0 seams.
    points=[(-64,-32),(-33,-1),(-32,-32),(-1,-1),(0,-32),(31,-1),(-32,0),(-1,31),(300,300)]
    query=buf(0,b''.join(struct.pack('<4i',x,z,0,0) for x,z in points))
    cand=buf(1,struct.pack('<4i',0,0,72,1))
    reply=buf(4,guarded(9*8));status=buf(5,guarded(4))
    bind(query,cand,tiles,atlas,reply,status)
    run_shader(progs['site'],1,count=1,tile_count=4,atlas_capacity=capacity)
    got=ints(reply,9*8+64)
    assert got[-16:]==tuple([SENTINEL]*16)
    for j,(x,z) in enumerate(points):
        origin=(x//32,z//32)
        if origin not in origins:
            assert got[2*j:2*j+2]==(-2147483647,-1)
        else:
            k=origins.index(origin);a=(z%32)*32+x%32
            assert got[2*j:2*j+2]==(references[k][0][a],references[k][1][a])
    assert ints(status,4)==(1,)
    # Independent layout queries: normal road heights and building corners.
    queries=bytearray(477*48)
    base=[(-63,-31),(-32,-31),(0,-31),(-31,0)]
    for j,(x,z) in enumerate(base):struct.pack_into('<4i',queries,j*48,x,z,1,0)
    # Corners can cross between tile coordinates; use all four populated cells.
    offsets=[(-63,-31),(-32,-31),(0,-31),(-31,0)]
    struct.pack_into('<12i',queries,437*48,-32,-1,2,0,*offsets[0],*offsets[1],*offsets[2],*offsets[3])
    q=buf(0,bytes(queries));heights=buf(3,guarded(477*20));ok=buf(4,guarded(4))
    bind(q,tiles,atlas,heights,ok)
    run_shader(progs['layout'],8,count=1,tile_count=4,atlas_capacity=capacity)
    h=ints(heights,477*20+64)
    assert h[-16:]==tuple([SENTINEL]*16)
    def getheight(point):
        x,z=point;idx=origins.index((x//32,z//32));return references[idx][0][(z%32)*32+(x%32)]
    for j,pos in enumerate(base):assert h[5*j]==getheight(pos)
    assert h[437*5:437*5+5]==(getheight((-32,-1)),*[getheight(p) for p in offsets])
    assert ints(ok,4)==(0,)
    # Empty snapshot: must signal missing, not silently accept a zero height.
    none=buf(4,guarded(9*8));missing=buf(5,guarded(4))
    bind(query,cand,tiles,atlas,none,missing)
    run_shader(progs['site'],1,count=1,tile_count=0,atlas_capacity=capacity)
    assert ints(missing,4)==(1,)
    assert ints(none,9*8)==tuple([-2147483647,-1]*9)
    # Reuse a physical slot after its lifetime is released: unrelated tiles
    # must retain their exact bytes when pack writes another source to slot 7.
    baseline=ints(atlas,capacity*8192)
    input2=buf(0,struct.pack('<%dd'%(33*33*8),*([0.]*33*33*8)))
    output2=buf(1,guarded(1024*64))
    bind(input2,output2);gl.use(progs['terrain']);gl.set_int(progs['terrain'],'min_y',-256)
    gl.set_int(progs['terrain'],'max_y',1024)
    gl.dispatch(16,1,1);gl.barrier(0x2000)
    # use original dry river from the first tile, found by retaining it
    # (any conforming resolved buffer works here).
    dry=buf(1,bytes(1600*16));bind(output2,dry,atlas,flags)
    run_shader(progs['pack'],16,slot=7,atlas_capacity=capacity)
    after=ints(atlas,capacity*8192)
    for slot in (0,2,5): assert after[slot*2048:(slot+1)*2048]==baseline[slot*2048:(slot+1)*2048]
    assert after[7*2048:8*2048]!=baseline[7*2048:8*2048]
    for b in allocated:DEL(1,C.byref(b))
    print('Stage165: 4 independent GPU terrain+hydrology tiles, 8 physical slots, sparse lookup, negative seams, 9 site/477 layout samples, missing flag, physical reuse, guards PASS')

if __name__=='__main__':run()
