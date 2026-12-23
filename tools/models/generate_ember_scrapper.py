#!/usr/bin/env python3
"""Build an OptiCraft-authored recolor and compact variant from its own zombie rig."""
from pathlib import Path
import io
import json
import struct
from PIL import Image

def generate(source: Path, dest: Path):
    with source.open("rb") as f:
        assert f.read(4) == b"glTF"
        f.read(8)
        n, kind = struct.unpack("<II", f.read(8))
        assert kind == 0x4e4f534a
        scene = json.loads(f.read(n))
        n, kind = struct.unpack("<II", f.read(8))
        assert kind == 0x004e4942
        buf = bytearray(f.read(n))
    assert [n["name"] for n in scene["nodes"]][:6] == [
        "Body", "Head", "Left_Arm", "Right_Arm", "Left_Leg", "Right_Leg"]
    views = scene["bufferViews"]
    view = views[scene["images"][0]["bufferView"]]
    start = view.get("byteOffset", 0)
    baked = Image.open(io.BytesIO(buf[start:start+view["byteLength"]])).convert("RGB")
    def tint(c):
        r,g,b=c
        if c == (28,22,30) or r>125 or g>119 or (r==g==b):
            return c
        if g > r and g > b:
            return (min(255,r+12), max(0,g-4), max(0,b-12))
        if r>g*1.26 and r>=b:
            return (min(255,r+33), min(255,g+9), max(0,b-30))
        if b>g:
            return (min(255,r+8), min(255,g+2), max(0,b-15))
        return c
    baked.putdata([tint(c) for c in baked.get_flattened_data()]
                  if hasattr(baked,"get_flattened_data") else [tint(c) for c in baked.getdata()])
    tex=io.BytesIO()
    baked.save(tex,format="PNG",optimize=True)
    buf+=bytes((-len(buf))%4)
    view["byteOffset"]=len(buf)
    view["byteLength"]=len(tex.getvalue())
    buf+=tex.getvalue()

    mesh=scene["meshes"][0]["primitives"][0]["attributes"]
    def attr(key, fmt):
        a=scene["accessors"][mesh[key]]
        v=views[a["bufferView"]]
        stride=v.get("byteStride",struct.calcsize(fmt))
        off=v.get("byteOffset",0)+a.get("byteOffset",0)
        return a,[off+i*stride for i in range(a["count"])]
    p,positions=attr("POSITION","<3f")
    _,normals=attr("NORMAL","<3f")
    _,joint=attr("JOINTS_0","<4H")
    from math import sqrt
    values=[]
    for x,n,j in zip(positions,normals,joint):
        xyz=list(struct.unpack_from("<3f",buf,x))
        bones=struct.unpack_from("<4H",buf,j)
        if bones[0] in (2,3):
            pivot=scene['nodes'][bones[0]]['translation'][0]
            xyz[0]=pivot+(xyz[0]-pivot)*.82
            normal=list(struct.unpack_from("<3f",buf,n))
            normal[0]/=.82
            mag=sqrt(sum(k*k for k in normal))
            if mag:struct.pack_into("<3f",buf,n,*(k/mag for k in normal))
        struct.pack_into("<3f",buf,x,*xyz)
        values.append(xyz)
    p["min"],p["max"]=[[f(v[i] for v in values) for i in range(3)] for f in (min,max)]
    scene["asset"]["generator"]="OptiCraft Ember Scrapper compact variant of original voxel zombie"
    scene["images"][0]["name"]="Ember Scrapper Moss and Russet Atlas"
    scene["materials"][0]["name"]="Ember Scrapper | Pixel Atlas"
    scene["buffers"][0]["byteLength"]=len(buf)
    buf+=bytes((-len(buf))%4)
    meta=json.dumps(scene,separators=(',',':'),ensure_ascii=False).encode()
    meta+=b' '*((-len(meta))%4)
    dest.write_bytes(struct.pack('<4sII',b'glTF',2,28+len(meta)+len(buf))+
                     struct.pack('<II',len(meta),0x4e4f534a)+meta+
                     struct.pack('<II',len(buf),0x004e4942)+buf)
if __name__=="__main__":
    root=Path(__file__).resolve().parents[2]
    import sys
    generate(Path(sys.argv[1]) if len(sys.argv)>1 else root/'assets/mobs/zombie_voxel.glb',
             root/'assets/mobs/ember_scrapper.glb')
