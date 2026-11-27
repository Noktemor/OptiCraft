#!/usr/bin/env python3
"""Stage174/175: real GPU village result -> chunk overlay application.

Executes the production GLSL filter and rasterizer on surfaceless Mesa/EGL;
compares exact 16-bit block IDs and 8-bit metadata with a separately ordered
CPU reference built from the game's *actual* structures.struct voxel pack.
The game-world writeback/snapshot integration is deliberately out of scope.
"""
import ctypes as C
import random
import struct
import sys
from pathlib import Path
import test_vulkan_stage90_93_climate as gl

GL_STORAGE=0x90D2
SENTINEL=0x12347ace
SLOT_MAX=768
programs={p:gl.program(p,b'uniform int originX,originY,originZ; uniform uint capacity;') for p in
          ('worldgen_village_overlay_filter.comp','worldgen_village_overlay_tile_bins.comp','worldgen_village_overlay_apply.comp')}
compare_shader=gl.program('worldgen_village_snapshot_compare.comp',b'')
seti=gl.gl('glUniform1i',None,[gl.i,gl.i])
setui=gl.gl('glUniform1ui',None,[gl.i,gl.u])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])


def unpack(name):
    a=(gl.ROOT/'assets/structures/structures.struct').read_bytes()
    assert a[:4]==b'OSTR' and struct.unpack_from('<H',a,4)[0]==1
    n,index_start,data_start=struct.unpack_from('<HII',a,6)
    names=('Cottage_Oak','Cottage_Birch','Farm','Well')
    result={}
    for i in range(n):
        at=index_start+i*44
        nm=a[at:at+24].split(b'\0')[0].decode()
        width,height,depth,px,pz=struct.unpack_from('<HHHhh',a,at+24)
        offset,count,flags=struct.unpack_from('<IIH',a,at+34)
        assert not flags
        rec=[]
        for j in range(count):
            x,y,z,id,meta,rot=struct.unpack_from('<hhhHBB',a,offset+j*10)
            rec.append((x-px,y,z-pz,(id|(meta<<16)|(rot<<24))))
        rec.sort(key=lambda v:v[:3])
        result[nm]=rec
    return [result[n] for n in names]


def pack_catalog(templates):
    descriptors=[]; records=[]; cursor=0
    for t in templates:
        lo=[min(v[j] for v in t) for j in range(3)]
        hi=[max(v[j] for v in t) for j in range(3)]
        descriptors.extend((*lo,0,*hi,0,cursor,cursor+len(t),0,0));cursor+=len(t)
        records+=t
    assert len(descriptors)==48
    return struct.pack('<%di'%len(descriptors),*descriptors)+b''.join(struct.pack('<4i',*r) for r in records)


def alloc(buffers,slot,data):
    b=gl.buffer(slot,data);buffers.append(b);return b


def read(buf,n):
    a=C.create_string_buffer(n)
    gl.bind(GL_STORAGE,buf);gl.getsub(GL_STORAGE,0,n,a)
    assert gl.err()==0
    return a.raw


def u32(data):return struct.unpack('<%dI'%(len(data)//4),data)

def signed32(n):return (n+(1<<31))%(1<<32)-(1<<31)

def run(cmds,site_counts,origin,cap=SLOT_MAX,check_error=False,templates=None):
    if templates is None:templates=unpack(None)
    assert sum(site_counts)==len(cmds)
    offs=[];pos=0
    for n in site_counts:offs.append(pos);pos+=n
    # Random base with both air/stone and nonzero direction metadata.
    rnd=random.Random(514+origin[0]+len(cmds))
    original=[rnd.choice([0,0,5,5,5,7,2]) for _ in range(32768)]
    meta=[rnd.randrange(4) for _ in range(32768)]
    basewords=[original[j]|(original[j+1]<<16) for j in range(0,32768,2)]
    metawords=[sum(meta[g*4+j]<<(j*8) for j in range(4)) for g in range(8192)]
    input_blocks=struct.pack('<%dI'%len(basewords),*basewords)
    input_meta=struct.pack('<%dI'%len(metawords),*metawords)
    catalogue=pack_catalog(templates)
    if not cmds:cmds=[(0,0,0,0)] # zero command GPU buffer must be bound
    raw_commands=b''.join(struct.pack('<4i',*c) for c in cmds)
    buffers=[]
    commands=alloc(buffers,0,raw_commands)
    summary=alloc(buffers,1,struct.pack('<4I',sum(site_counts),len(site_counts),0,0))
    offsets=alloc(buffers,2,struct.pack('<%dI'%max(1,len(offs)),*(offs or [0])))
    cat=alloc(buffers,3,catalogue)
    indices=alloc(buffers,4,bytes(SLOT_MAX*4)+struct.pack('<16I',*([SENTINEL]*16)))
    stats=alloc(buffers,5,bytes(16)+struct.pack('<16I',*([SENTINEL]*16)))
    gl.use(programs['worldgen_village_overlay_filter.comp'])
    for k,v in zip(('originX','originY','originZ'),origin):seti(gl.loc(programs['worldgen_village_overlay_filter.comp'],k.encode()),v)
    setui(gl.loc(programs['worldgen_village_overlay_filter.comp'],b'capacity'),cap)
    gl.dispatch(1,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    count,flags,sites,total=u32(read(stats,16))
    assert sites==len(site_counts) and total==sum(site_counts)
    assert list(u32(read(indices,(SLOT_MAX+16)*4))[-16:])==[SENTINEL]*16
    assert list(u32(read(stats,80))[-16:])==[SENTINEL]*16
    if check_error:assert flags!=0 and count==0
    else:assert flags==0,(flags,count,origin,cap)
    ix=u32(read(indices,count*4)) if count else []

    # Independent CPU reference (roads followed by all buildings per village).
    expected_ids=original[:];expected_meta=meta[:]
    changes=[0]*32768
    def write(wx,wy,wz,value,rotation=0):
        lx,ly,lz=wx-origin[0],wy-origin[1],wz-origin[2]
        if not (0<=lx<32 and 0<=ly<32 and 0<=lz<32):return
        index=ly*1024+lz*32+lx
        b_id=value&65535;m=(value>>16)&255;rotate=(value&0x1000000)!=0
        if expected_ids[index]!=b_id:
            expected_ids[index]=b_id;expected_meta[index]=0;changes[index]+=1
        if b_id and (m or rotate):
            if rotate:m=(m&~3)|((m+rotation)&3)
            if expected_meta[index]!=m:
                expected_meta[index]=m;changes[index]+=1
    ordered=[]
    idx=0
    for n in site_counts:
        batch=list(enumerate(cmds[idx:idx+n],idx))
        for step in (1,0):
            for i,c in batch:
                if (c[3]==1)!=bool(step):continue
                ordered.append(i)
                if check_error:continue
                x,y,z,code=c
                if code==1:
                    for dz in (-1,0,1):
                        for dx in (-1,0,1):
                            for dy in range(5):write(x+dx,y+dy,z+dz,5 if dy==0 else 0)
                else:
                    rot=(code-2)%4
                    for ox,oy,oz,v in templates[(code-2)//4]:
                        if rot==1:rx,rz=-oz,ox
                        elif rot==2:rx,rz=-ox,-oz
                        elif rot==3:rx,rz=oz,-ox
                        else:rx,rz=ox,oz
                        write(x+rx,y+oy,z+rz,v,rot)
        idx+=n
    selected=set(ordered)
    assert set(ix).issubset(selected)
    if check_error:assert count==0
    else:
        # Real GPU culler may conservatively keep commands whose bounding box
        # spans our chunk but whose sparse voxel template has no actual voxel.
        assert len(ix)==len(set(ix)) and list(ix)==sorted(ix,key=ordered.index),(ix,ordered)

    # Stage184: independently dispatch stable 8^3 spatial bins, one per tile.
    bins=alloc(buffers,4,bytes((64+64*SLOT_MAX)*4)+struct.pack('<16I',*([SENTINEL]*16)))
    for slot,b in enumerate([commands,indices,stats,cat,bins]):gl.bbase(GL_STORAGE,slot,b)
    gl.use(programs['worldgen_village_overlay_tile_bins.comp'])
    for k,v in zip(('originX','originY','originZ'),origin):seti(gl.loc(programs['worldgen_village_overlay_tile_bins.comp'],k.encode()),v)
    setui(gl.loc(programs['worldgen_village_overlay_tile_bins.comp'],b'capacity'),cap)
    gl.dispatch(64,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    packed_bins=u32(read(bins,(64+64*SLOT_MAX+16)*4))
    assert packed_bins[-16:]==(SENTINEL,)*16
    for tile in range(64):
        tx=tile%4;tz=(tile//4)%4;ty=tile//16
        got=list(packed_bins[64+tile*SLOT_MAX:64+tile*SLOT_MAX+packed_bins[tile]])
        assert packed_bins[tile]<=count
        assert got==sorted(set(got)),(tile,got)
        for member in got:assert member<count
    if check_error:assert sum(packed_bins[:64])==0
    base=alloc(buffers,0,input_blocks)
    blocks=alloc(buffers,1,input_blocks)
    metadata=alloc(buffers,2,input_meta)
    changed=alloc(buffers,7,bytes(8192*4)+struct.pack('<16I',*([SENTINEL]*16)))
    for slot,b in enumerate([bins,blocks,metadata,commands,indices,stats,cat,changed]):gl.bbase(GL_STORAGE,slot,b)
    gl.use(programs['worldgen_village_overlay_apply.comp'])
    for k,v in zip(('originX','originY','originZ'),origin):seti(gl.loc(programs['worldgen_village_overlay_apply.comp'],k.encode()),v)
    setui(gl.loc(programs['worldgen_village_overlay_apply.comp'],b'capacity'),cap)
    gl.dispatch(128,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    outblocks=u32(read(blocks,len(input_blocks)))
    outmeta=u32(read(metadata,len(input_meta)))
    outchanged=u32(read(changed,(8192+16)*4))
    assert list(outchanged[-16:])==[SENTINEL]*16
    decoded=[w&65535 for w in outblocks for _ in (0,)]
    if not check_error:
        expblocks=[expected_ids[i]|(expected_ids[i+1]<<16) for i in range(0,32768,2)]
        expmeta=[sum(expected_meta[g*4+j]<<(j*8) for j in range(4)) for g in range(8192)]
        expchanges=[sum(changes[4*g:4*g+4]) for g in range(8192)]
        if tuple(outblocks)!=tuple(expblocks):
            p=next(i for i,(a,b) in enumerate(zip(outblocks,expblocks)) if a!=b)
            raise AssertionError(f'blocks mismatch: word={p} actual={hex(outblocks[p])} expected={hex(expblocks[p])}')
        if tuple(outmeta)!=tuple(expmeta):
            p=next(i for i,(a,b) in enumerate(zip(outmeta,expmeta)) if a!=b)
            raise AssertionError(f'metadata mismatch: group={p} actual={hex(outmeta[p])} expected={hex(expmeta[p])}')
        assert outchanged[:8192]==tuple(expchanges)
    else:
        assert outblocks==u32(input_blocks) and outmeta==u32(input_meta)
    # Stage177: the real shader compares the final packed block + metadata
    # snapshot with the original, not just with an independently computed CPU
    # result. This is the certificate consumed by the preview-only Vulkan API.
    orig_words=u32(input_blocks+input_meta)
    final_words=tuple(outblocks)+tuple(outmeta)
    mismatches=[i for i,(a,b) in enumerate(zip(orig_words,final_words)) if a!=b]
    first=min(mismatches,default=0xffffffff)
    ssbo_src=alloc(buffers,0,input_blocks+input_meta)
    ssbo_dst=alloc(buffers,1,struct.pack('<24576I',*final_words))
    ssbo_result=alloc(buffers,2,struct.pack('<4I',0,0xffffffff,0,0))
    gl.use(compare_shader);gl.dispatch(96,1,1);gl.barrier(0x2000|0x0200)
    actual=u32(read(ssbo_result,16))
    expected=(len(mismatches),first,sum(i<16384 for i in mismatches),
              sum(i>=16384 for i in mismatches))
    assert actual==expected,(actual,expected)
    if check_error:assert actual==(0,0xffffffff,0,0)
    for b in buffers:delete(1,C.byref(b))
    return count,sum(changes)


def main():
    t=unpack(None)
    print('Loaded real village templates:',[len(s) for s in t])
    tests=[
        ([],[],(0,64,0)),
        ([(7,72,7,14),(7,72,7,1),(8,72,7,1),(2,72,2,2),(24,73,23,7)], [3,2],(0,64,0)),
        ([(0,70,-6,14),(-3,69,-3,1),(-3,69,-1,1),(2,70,2,6),(-7,69,-4,3)], [3,2],(-32,64,-32)),
        ([(33,68,28,1),(33,69,28,10),(29,68,33,11),(31,70,30,14)], [4],(32,64,0)),
    ]
    c=0;updates=0
    for commands,counts,org in tests:
        n,edits=run(commands,counts,org,templates=t);c+=n;updates+=edits
        print('Stage175 origin=',org,'selected=',n,'voxel edits=',edits,'CPU/GPU exact PASS')
    # Stage184: deterministic spatial bins must preserve overlapping writes
    # at 8-block tile boundaries, both signs of chunk coordinates and all
    # four template rotations. Mix roads, wells, farms and cottages.
    randomized=random.Random(184)
    for case,origin in enumerate(((0,64,0),(-64,64,32),(64,32,-64))):
        commands=[]
        for i in range(56):
            x=origin[0]+randomized.randrange(-12,44)
            y=origin[1]+randomized.randrange(-9,29)
            z=origin[2]+randomized.randrange(-12,44)
            code=1 if i%3==0 else 2+(i%4)*4+((i//4)%4)
            commands.append((x,y,z,code))
        n,edits=run(commands,[14]*4,origin,templates=t)
        print('Stage184 randomized tile-boundary case',case,'selected',n,'edits',edits,'CPU/GPU exact PASS')
    # Failure paths must preserve pre-existing blocks and metadata.
    run([(1,72,1,18)],[1],(0,64,0),check_error=True,templates=t)
    run([(3,72,3,1),(4,72,4,1)],[2],(0,64,0),cap=1,check_error=True,templates=t)
    print('Stage174/175: real GLSL filter/apply on Mesa, order, rotations, structures, guards, failures PASS')

if __name__=='__main__':main()
