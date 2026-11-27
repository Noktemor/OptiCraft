#!/usr/bin/env python3
"""Actual adapted EGL Count/Emit: indirect voxel ABI vs dense legacy, not Vulkan validation."""
import ctypes as C
import runpy,struct
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
for k in ('shader','buffer','use','attach','link','newprog','getpr','bind','getsub','dispatch','barrier','err','u','i','SHADERS'):
    globals()[k]=ns[k]
def prog(name):
    p=newprog();attach(p,shader(SHADERS/name));link(p);ok=i();getpr(p,0x8B82,C.byref(ok));assert ok.value,name;return p
def pack(w):return struct.pack(f'{len(w)}I',*w)
def read(b,n):
    out=(u*n)();bind(0x90D2,b);getsub(0x90D2,0,4*n,out);return list(out)
N=32768
# Three logical slots. All six axial links of job slot 1 reference slot 2;
# use an arbitrary nonidentity mapping of dense pages in each channel.
# Slot 0 is unrelated (poison); it must never influence the result.
D=[16384,8192,8192]
MAP=[[2,0,1],[1,2,0],[2,1,0]]
MATERIAL=[0]*65536;MATERIAL[1]=3;MATERIAL[2]=1;MATERIAL[40000]=3
MISC_MATERIAL=[0]*(65536*4)
for mid,flags in [(1,33),(2,2),(3,4),(4,8),(40000,33)]:MISC_MATERIAL[mid*4+3]=flags

def fixture(kind):
    blocks=[[0]*N for _ in range(3)]
    if kind==0:blocks[1]=[1]*N;blocks[2]=[0]*N
    elif kind==1:
        blocks[1]=[40000 if j%2==0 else 1 for j in range(N)];blocks[2]=[0 if j%2==0 else 1 for j in range(N)]
    else:
        for j in (0,31,1023,31744,32767,12345,12346):blocks[1][j]=[1,2,3,4][j%4]
        blocks[2]=[0 if j%5 else 1 for j in range(N)]
    blocks[0]=[40000]*N
    meta=[bytes(N),bytes([0x01,0x23,0x45,0xF7])*(N//4),bytes([0,1,2,3])*(N//4)]
    light=[bytes(N),bytes([0xFF,0x80,0x01,0x20])*(N//4),bytes((j*7)%251 for j in range(N))]
    raw=[[list(struct.unpack(f'{D[0]}I',struct.pack(f'{N}H',*b))) for b in blocks],
         [list(struct.unpack(f'{D[1]}I',b)) for b in meta],
         [list(struct.unpack(f'{D[2]}I',b)) for b in light]]
    return raw

def layout(raw,new,uniformMask):
    addresses=[[0]*3 for _ in range(3)];flags=[32 if new else 0]*3;payload=[]
    for c in range(3):
        data=[0xDEADBEEF]*(3*D[c]);end=0
        for slot in range(3):
            w=raw[c][slot];inline=new and (uniformMask&(1<<c)) and all(x==w[0] for x in w)
            if inline:
                addresses[c][slot]=w[0];flags[slot]|=64<<c
            else:
                base=(MAP[c][slot] if new else slot)*D[c];addresses[c][slot]=base
                data[base:base+D[c]]=w;end=max(end,base+D[c])
        payload.append(pack(data[:max(1,end)]))
    return addresses,flags,payload

def signed(v):return v if v<2**31 else v-2**32

def tables(a,flags,new,cap,misc):
    output=[]
    for j in range(3):
        links=[(2 if new else 2*D[0])]*6 if j==1 else [-1]*6
        ml=[(2 if new else 2*D[1])]*6 if j==1 else [-1]*6
        if misc:
            output.append(struct.pack('4I20i',a[0][j],a[1][j],0,cap,j*32,0,0,flags[j],*links,signed(a[2][j]) if new else -1,-1,*ml,-1,-1))
        else:
            output.append(struct.pack('4I12i',a[0][j],0,cap,1,j*32,0,0,flags[j],*links,signed(a[1][j]) if new else -1,signed(a[2][j]) if new else -1))
    return b''.join(output)

oc,oe=prog('voxel_count.comp'),prog('voxel_emit.comp')
mc,me=prog('voxel_misc_count.comp'),prog('voxel_misc_emit.comp')
def run(raw,new,mask,misc):
    a,f,p=layout(raw,new,mask)
    table=2 if misc else 1;counter=6 if misc else 2;geo=7 if misc else 3;stride=8 if misc else 2
    buffer(0,pack([0,1,0,0]),0x8A11)
    if misc:
        buffer(0,p[0]);buffer(1,p[1]);buffer(3,pack(MISC_MATERIAL));buffer(4,bytes(8));buffer(5,bytes(8));buffer(8,pack([1]))
    else:
        buffer(0,p[0]);buffer(4,pack(MATERIAL));buffer(5,bytes(48));buffer(6,pack([1]));buffer(7,bytes(16));buffer(8,p[1]);buffer(9,p[2]);buffer(10,bytes(16))
    buffer(table,tables(a,f,new,0,misc));c=buffer(counter,bytes(4));buffer(geo,bytes(32))
    use(mc if misc else oc);dispatch(512 if misc else 192,1,1);barrier(0x2000|0x0200);assert err()==0
    n=read(c,1)[0]
    buffer(table,tables(a,f,new,n,misc));c=buffer(counter,bytes(4));g=buffer(geo,pack([0xBADF00D]*(max(1,n)*stride+8)))
    use(me if misc else oe);dispatch(512 if misc else 192,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read(c,1)==[n];out=read(g,max(1,n)*stride+8);assert out[n*stride:]==[0xBADF00D]*(len(out)-n*stride)
    return sorted(tuple(out[i:i+stride]) for i in range(0,n*stride,stride))

cases=0
for kind in range(3):
    raw=fixture(kind)
    for misc in (False,True):
        expected=run(raw,False,0,misc)
        for mask in (0,1,2,4,7):
            actual=run(raw,True,mask,misc)
            assert actual==expected,(kind,misc,mask,len(actual),len(expected));cases+=1
        print('Stage23 EGL indirect page equivalence:',kind,'misc' if misc else 'opaque',len(expected),'rectangles')
print(f'Stage23: {cases} dense/inline mixed ABI comparisons PASS (not Vulkan)')

# Actual graphics vertex pulling: compare packed light and positions for
# opaque boundary faces and misc quads under each storage representation.
gl=ns['gl'];feedback=gl('glTransformFeedbackVaryings',None,[u,i,C.POINTER(C.c_char_p),u])
vaoGen=gl('glGenVertexArrays',None,[i,C.POINTER(u)]);vaoBind=gl('glBindVertexArray',None,[u])
enable=gl('glEnable',None,[u]);disable=gl('glDisable',None,[u]);begin=gl('glBeginTransformFeedback',None,[u]);end=gl('glEndTransformFeedback',None,[])
draw=gl('glDrawArraysInstanced',None,[u,i,i,i]);vao=u();vaoGen(1,C.byref(vao));vaoBind(vao)
def vertex_prog(name,light):
    p=newprog();attach(p,shader(SHADERS/name));varyings=(C.c_char_p*2)(b'worldPosition',light);feedback(p,2,varyings,0x8C8C)
    link(p);ok=i();getpr(p,0x8B82,C.byref(ok));assert ok.value;return p
vp=vertex_prog('voxel_textured.vert',b'vPackedLight');mp=vertex_prog('voxel_misc.vert',b'packedLight')
def capture(p,n):
    use(p);b=buffer(0,bytes(n*6*16),0x8C8E);enable(0x8C89);begin(4);draw(4,0,6,n);end();disable(0x8C89)
    barrier(0x0200|0x0800);assert err()==0
    data=read(b,n*6*4);return [data[j] for j in range(len(data)) if j%4==3],data
# Test all directions; own metadata word 0, neighbor light varies by byte.
raw=fixture(0);raw[1]=[[0]*D[1] for _ in range(3)];raw[2][2]=[0xFF802001]*D[2]
face_cells=[(0,7,9),(31,7,9),(9,0,7),(9,31,7),(9,7,0),(9,7,31),(5,5,5)]
faces=[v for f,(x,y,z) in enumerate(face_cells) for v in (x|y<<5|z<<10|(f%6)<<15|1<<18,1<<2)]
materials=pack([0,0,0,0,0,0,0,1]);uvs=struct.pack('4f4I',0,0,1,1,0,0,0,0)*6
projection=struct.pack('32f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,*([0]*16))
refs={}
for new in (False,True):
    for mask in ((0,) if not new else (0,7)):
        a,f,p=layout(raw,new,mask)
        buffer(0,projection,0x8A11)
        buffer(0,tables(a,f,new,0,False));buffer(1,pack(faces));buffer(2,materials);buffer(3,uvs);buffer(4,p[1]);buffer(5,p[2]);buffer(6,p[0]);lights,values=capture(vp,7)
        assert set(lights)-{0},lights
        if not new:refs['opaque']=values
        else:assert values==refs['opaque'],('opaque',mask)
        buffer(2,tables(a,f,new,0,True));buffer(3,materials);buffer(7,pack([v for j in (0,1,2,3,31,1024) for v in (1,1,j,6,0,0,0,0)]));buffer(9,uvs);buffer(10,p[2]);buffer(24,bytes(24));lights,values=capture(mp,6)
        assert set(lights)=={255,128,1,32},lights
        if not new:refs['misc']=values
        else:assert values==refs['misc'],('misc',mask)
print('Stage23 EGL vertex transform feedback: opaque/misc positions and light match, dense/inline and cross-chunk reads PASS')
