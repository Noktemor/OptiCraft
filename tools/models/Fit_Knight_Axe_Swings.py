#!/usr/bin/env python3
"""Опускает плоскость двух рубящих клипов, не меняя меш и остальные клипы.
Требуются NumPy и SciPy только для офлайн-пересборки GLB.
"""
from pathlib import Path
import argparse,json,struct
import numpy as np
from scipy.spatial.transform import Rotation,Slerp

profile = {
    "Attack_Slash": [(0,0),(.23,0),(.33,37),(.385,43),(.46,46),(.55,37),(.69,0),(.95,0)],
    "Attack_Double": [(0,0),(.22,0),(.34,38),(.41,44),(.52,35),(.62,0),
                      (.82,0),(.93,39),(1.01,46),(1.10,44),(1.18,34),(1.29,0),(1.52,0)],
}

def apply(source: Path, output: Path):
    if source.resolve() == output.resolve():
        raise ValueError("Сохраняйте результат отдельно от исходного GLB.")
    data=source.read_bytes()
    json_bytes=struct.unpack_from("<I",data,12)[0]
    scene=json.loads(data[20:20+json_bytes])
    binary=bytearray(data[28+json_bytes:])
    lengths={"SCALAR":1,"VEC3":3,"VEC4":4}
    parents={child:i for i,node in enumerate(scene["nodes"]) for child in node.get("children",[])}

    def read(index):
        accessor=scene["accessors"][index]
        view=scene["bufferViews"][accessor["bufferView"]]
        size=lengths[accessor["type"]]
        assert accessor["componentType"]==5126
        offset=view.get("byteOffset",0)+accessor.get("byteOffset",0)
        return np.ndarray((accessor["count"],size),"<f4",binary,offset,(view.get("byteStride",size*4),4)).copy()

    def append(values,kind):
        raw=np.asarray(values,dtype="<f4").tobytes()
        binary.extend(b"\0"*((-len(binary))%4))
        view=len(scene["bufferViews"])
        scene["bufferViews"].append({"buffer":0,"byteOffset":len(binary),"byteLength":len(raw)})
        binary.extend(raw)
        index=len(scene["accessors"])
        accessor={"bufferView":view,"componentType":5126,"type":kind,"count":len(values)}
        if kind=="SCALAR":
            accessor["min"]=[float(values[0])]
            accessor["max"]=[float(values[-1])]
        scene["accessors"].append(accessor)
        return index

    count=0
    for clip in scene["animations"]:
        if clip["name"] not in profile:continue
        arm=None
        rotations={}
        for channel in clip["channels"]:
            target=channel["target"]
            if target["path"]!="rotation":continue
            index=target["node"]
            sampler=clip["samplers"][channel["sampler"]]
            key_times=read(sampler["input"]).ravel()
            rotations[index]=(key_times,Slerp(key_times,Rotation.from_quat(read(sampler["output"]))))
            if scene["nodes"][index]["name"]=="Left_Arm":arm=index,channel
        assert arm is not None
        index,channel=arm
        times=rotations[index][0]
        points=np.array(profile[clip["name"]])
        # Добавляем ключи внутри рубящей части, чтобы плечо не перескакивало
        # с позы замаха сразу к низкой позе. Начало и конец клипа сохранены.
        key_times=np.unique(np.concatenate((times,np.linspace(times[0],times[-1],round(float(times[-1])*60)+1),
                            points[:,0].astype(np.float32)))).astype(np.float32)
        key_times=key_times[(key_times>=times[0])&(key_times<=times[-1])]

        def local(node,t):
            if node in rotations:
                kt,fn=rotations[node]
                return fn(np.clip(t,kt[0],kt[-1]))
            return Rotation.from_quat(scene["nodes"][node].get("rotation",[0,0,0,1]))

        def ancestors(node,t):
            if node not in parents:return local(node,t)
            return ancestors(parents[node],t)*local(node,t)

        result=[]
        for t in key_times:
            delta=Rotation.from_euler("x",np.interp(t,points[:,0],points[:,1]),degrees=True)
            parent=ancestors(parents[index],t)
            q=(parent.inv()*delta*parent*local(index,t)).as_quat()
            if result and np.dot(q,result[-1])<0:q=-q
            result.append(q)
        channel["sampler"]=len(clip["samplers"])
        clip["samplers"].append({"input":append(key_times,"SCALAR"),"output":append(result,"VEC4"),
                                 "interpolation":"LINEAR"})
        count+=1
    assert count==len(profile)
    scene["buffers"][0]["byteLength"]=len(binary)
    encoded=json.dumps(scene,separators=(",",":")).encode("utf-8")
    encoded+=b" "*((-len(encoded))%4)
    binary.extend(b"\0"*((-len(binary))%4))
    with output.open("wb") as handle:
        handle.write(struct.pack("<4sII",b"glTF",2,28+len(encoded)+len(binary)))
        handle.write(struct.pack("<II",len(encoded),0x4E4F534A));handle.write(encoded)
        handle.write(struct.pack("<II",len(binary),0x004E4942));handle.write(binary)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    apply(args.source,args.output)
