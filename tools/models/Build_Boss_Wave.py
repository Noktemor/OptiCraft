#!/usr/bin/env python3
"""Собирает два цвета общей модели плитки ударной волны без внешних зависимостей."""
import json
import struct
import zlib
from pathlib import Path

def png(palette):
    def chunk(tag, contents):
        return struct.pack(">I",len(contents))+tag+contents+struct.pack(">I",zlib.crc32(tag+contents))
    rows=[]
    for y in range(8):
        row=bytearray([0])
        for x in range(8):
            tier=2 if x in (0,7) or y in (0,7) else ((x*11+y*17+x*y)%7==0)
            row.extend(palette[tier])
        rows.append(row)
    return (b"\x89PNG\r\n\x1a\n"
            +chunk(b"IHDR",struct.pack(">IIBBBBB",8,8,8,2,0,0,0))
            +chunk(b"IDAT",zlib.compress(b"".join(rows)))+chunk(b"IEND",b""))

def build(output,names=("Knight","Sun"),palettes=(
        ((111,195,237),(204,252,255),(59,113,191)),
        ((244,154,28),(255,242,140),(232,66,16))),
        low=(-.57,0,-.57),high=(.57,.45,.57),generator="Build_Boss_Wave.py"):
    coords=[]; normals=[]; uv=[]; indices=[]
    for side in range(6):
        axis=side//2
        sign=1 if side%2 else -1
        a,b=(axis+1)%3,(axis+2)%3
        for u,v in [(0,0),(1,0),(1,1),(0,1)]:
            point=list(low)
            point[axis]=high[axis] if sign>0 else low[axis]
            point[a]=high[a] if u else low[a]
            point[b]=high[b] if v else low[b]
            coords.extend(point)
            normals.extend(sign if k==axis else 0 for k in range(3))
            uv.extend((u,v))
        indices.extend(side*4+i for i in ([0,1,2,0,2,3] if sign>0 else [0,2,1,0,3,2]))

    binary=bytearray()
    views=[]
    def append(contents):
        binary.extend(b"\0"*(-len(binary)%4))
        views.append({"buffer":0,"byteOffset":len(binary),"byteLength":len(contents)})
        binary.extend(contents)

    for data,s in [(coords,"f"),(normals,"f"),(uv,"f"),(indices,"H")]:
        append(struct.pack("<"+s*len(data),*data))
    for palette in palettes:
        append(png(palette))
    binary.extend(b"\0"*(-len(binary)%4))
    count=len(names)
    document={
        "asset":{"version":"2.0","generator":generator},"scene":0,
        "scenes":[{"name":name,"nodes":[i]} for i,name in enumerate(names)],
        "nodes":[{"name":name,"mesh":i} for i,name in enumerate(names)],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},
                                 "indices":3,"material":i}]} for i in range(count)],
        "materials":[{"name":name,"pbrMetallicRoughness":{"baseColorTexture":{"index":i},
            "metallicFactor":0,"roughnessFactor":1}} for i,name in enumerate(names)],
        "samplers":[{"magFilter":9728,"minFilter":9728}],
        "textures":[{"source":i,"sampler":0} for i in range(count)],
        "images":[{"bufferView":4+i,"mimeType":"image/png"} for i in range(count)],
        "buffers":[{"byteLength":len(binary)}],"bufferViews":views,
        "accessors":[
            {"bufferView":0,"componentType":5126,"count":24,"type":"VEC3","min":low,"max":high},
            {"bufferView":1,"componentType":5126,"count":24,"type":"VEC3"},
            {"bufferView":2,"componentType":5126,"count":24,"type":"VEC2"},
            {"bufferView":3,"componentType":5123,"count":36,"type":"SCALAR"}]}
    header=json.dumps(document,separators=(",",":")).encode()
    header+=b" "*(-len(header)%4)
    total=28+len(header)+len(binary)
    output.write_bytes(struct.pack("<4sIIII",b"glTF",2,total,len(header),0x4E4F534A)
                       +header+struct.pack("<II",len(binary),0x004E4942)+binary)

if __name__=="__main__":
    build(Path(__file__).resolve().parents[2]/"assets/mobs/boss_ground_wave.glb")
