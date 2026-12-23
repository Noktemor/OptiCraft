#!/usr/bin/env python3
"""Both variants reuse the exact guardian rig and animation data."""
import json,struct,sys
from pathlib import Path
def read(path):
    data=Path(path).read_bytes()
    magic,version,n=struct.unpack_from('<4sII',data)
    assert magic==b'glTF' and version==2 and n==len(data)
    jn,jt=struct.unpack_from('<II',data,12);assert jt==0x4e4f534a
    j=json.loads(data[20:20+jn]);bn,bt=struct.unpack_from('<II',data,20+jn)
    assert bt==0x004e4942 and 28+jn+bn==len(data)
    return j,data[28+jn:]
def access(j,b,i):
    a=j["accessors"][i];v=j["bufferViews"][a["bufferView"]]
    off=v.get("byteOffset",0)+a.get("byteOffset",0)
    return b[off:off+v["byteLength"]]
old,ob=read(sys.argv[1]);new,nb=read(sys.argv[2])
assert old["nodes"]==new["nodes"]
assert old["skins"]==new["skins"]
assert access(old,ob,old["skins"][0]["inverseBindMatrices"])==access(new,nb,new["skins"][0]["inverseBindMatrices"])
assert len(old["animations"])==len(new["animations"])==5
for a,b in zip(old["animations"],new["animations"]):
    assert a["name"]==b["name"] and a["channels"]==b["channels"]
    for x,y in zip(a["samplers"],b["samplers"]):
        assert x["interpolation"]==y["interpolation"]
        for key in ("input","output"):
            assert access(old,ob,x[key])==access(new,nb,y[key])
op=old["meshes"][0]["primitives"][0]["attributes"]["POSITION"]
np=new["meshes"][0]["primitives"][0]["attributes"]["POSITION"]
assert access(old,ob,op)!=access(new,nb,np)
# Identical rig, fewer voxels in face; no independent original-model copy.
assert new["accessors"][np]["count"]<old["accessors"][op]["count"]
print("PASS exact skin/bind pose, all 5 animation clips, distinct unmasked geometry")
