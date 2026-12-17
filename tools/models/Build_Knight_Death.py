#!/usr/bin/env python3
"""Авторский клип Death_Kneel. Пересборка требует NumPy и SciPy."""
import argparse
import json
import struct
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation

TIMES=np.unique(np.r_[np.arange(0,1.72,1/45),.68,1.06,1.35,1.65,1.72]).astype("<f4")

def eased(t,start,end):
    x=np.clip((t-start)/(end-start),0,1)
    return float(x*x*(3-2*x))

def build(source,destination):
    raw=source.read_bytes()
    json_size=struct.unpack_from("<I",raw,12)[0]
    gltf=json.loads(raw[20:20+json_size])
    binary=bytearray(raw[28+json_size:])
    nodes=gltf["nodes"]
    skin=gltf["skins"][0]
    ids={n["name"]:i for i,n in enumerate(nodes)}
    parents={child:i for i,n in enumerate(nodes) for child in n.get("children",[])}
    def read(index,width):
        a=gltf["accessors"][index]
        v=gltf["bufferViews"][a["bufferView"]]
        dtype=np.dtype({5126:"<f4",5123:"<u2",5121:"u1"}[a["componentType"]])
        offset=v.get("byteOffset",0)+a.get("byteOffset",0)
        return np.ndarray((a["count"],width),dtype,binary,offset,(v.get("byteStride",width*dtype.itemsize),dtype.itemsize)).copy()
    def append(values,kind):
        raw=np.asarray(values,dtype="<f4").tobytes()
        binary.extend(b"\0"*(-len(binary)%4))
        gltf["bufferViews"].append({"buffer":0,"byteOffset":len(binary),"byteLength":len(raw)})
        binary.extend(raw)
        a={"bufferView":len(gltf["bufferViews"])-1,"componentType":5126,"count":len(values),"type":kind}
        if kind=="SCALAR": a.update(min=[float(values[0])],max=[float(values[-1])])
        gltf["accessors"].append(a)
        return len(gltf["accessors"])-1

    vertices=[]; indices=[]; weights=[]
    for scene in gltf["scenes"]:
        # Только тело: топор и щит не должны поднимать модель над землёй.
        mesh=next(nodes[i]["mesh"] for i in scene["nodes"] if i in range(len(nodes)) and "mesh" in nodes[i])
        for primitive in gltf["meshes"][mesh]["primitives"]:
            at=primitive["attributes"]
            pos=read(at["POSITION"],3)
            vertices.append(np.c_[pos,np.ones(len(pos))])
            indices.append(read(at["JOINTS_0"],4))
            weights.append(read(at["WEIGHTS_0"],4))
    vertices=np.concatenate(vertices)
    indices=np.concatenate(indices)
    weights=np.concatenate(weights)
    inverse=read(skin["inverseBindMatrices"],16).reshape(-1,4,4).transpose(0,2,1)
    # Переводим вершины в пространства суставов один раз, далее нужен только Y.
    skin_local=np.einsum("nkij,nj->nki",inverse[indices],vertices,optimize=True)
    trans=np.array([n.get("translation",[0,0,0]) for n in nodes],dtype=float)
    ident=Rotation.identity()
    rest=[Rotation.from_quat(n.get("rotation",[0,0,0,1])) for n in nodes]
    turn=lambda x: Rotation.from_euler("x",x,degrees=True)

    tracks={}
    by_time=[]
    for time in TIMES:
        down=eased(time,.08,.68)
        fall=eased(time,1.06,1.72)
        bow=eased(time,.04,.51)
        local=list(rest)
        move=trans.copy()
        def set_rot(name,r): local[ids[name]]=r
        # Левая стопа с коротким шагом вперёд. Таз выводится из её
        # положения: стойка на колене не зависит от угадывания высоты таза.
        support_thigh=turn(-119*down)
        support_shin=turn(4*down)
        thigh=turn(-119*down-36*fall)
        shin=turn(4*down+25*fall)
        ankle=turn(-2*down-7*fall)
        set_rot("Left_Leg",thigh)
        set_rot("Left_Leg_Shin",thigh.inv()*shin)
        set_rot("Left_Foot",shin.inv()*ankle)
        hip=trans[ids["Left_Leg"]]
        ankle_bind=trans[ids["Pelvis"]]+hip+trans[ids["Left_Leg_Shin"]]+trans[ids["Left_Foot"]]
        step=eased(time,.08,.43)
        lift=.17*np.sin(np.pi*step)
        planted=ankle_bind+np.array([-.02*step,lift,.41*step])
        pivot=planted-hip-support_thigh.apply(trans[ids["Left_Leg_Shin"]])-support_shin.apply(trans[ids["Left_Foot"]])
        rear_thigh=turn(43*down-16*fall);rear_shin=turn(103*down-42*fall)
        set_rot("Right_Leg",rear_thigh)
        set_rot("Right_Leg_Shin",rear_thigh.inv()*rear_shin)
        set_rot("Right_Foot",rear_shin.inv()*turn(53*down))
        set_rot("Right_Foot_Toes",turn(14*down))
        # Тяжесть падает на правый бок с поступательным движением вперёд.
        drop=Rotation.from_euler("zx",[-32*fall,66*fall],degrees=True)
        pivot+=np.array([.42*fall,-.57*fall,.54*fall])
        move[ids["Pelvis"]]=pivot
        set_rot("Pelvis",drop)
        set_rot("Spine_Lumbar",turn(9*bow))
        set_rot("Torso",Rotation.from_euler("zx",[7*down,12*bow],degrees=True))
        set_rot("Neck",turn(10*bow))
        set_rot("Head",turn(17*bow-19*fall))
        set_rot("Left_Arm",Rotation.from_euler("zx",[-14*down,9*down+60*fall],degrees=True))
        set_rot("Left_Forearm",turn(-24*down-42*fall))
        set_rot("Right_Arm",Rotation.from_euler("zx",[8*down+19*fall,-28*down+105*fall],degrees=True))
        set_rot("Right_Forearm",turn(-42*down-58*fall))
        set_rot("Cloth_Cape_Upper",turn(16*down-27*fall))
        set_rot("Cloth_Cape_Middle",turn(9*down+23*fall))
        set_rot("Cloth_Cape_Hem",turn(-16*fall))
        set_rot("Cloth_Scarf",turn(15*bow+37*fall))
        global_matrices={}
        def matrix(i):
            if i in global_matrices:return global_matrices[i]
            value=np.eye(4);value[:3,:3]=local[i].as_matrix();value[:3,3]=move[i]
            if i in parents:value=matrix(parents[i])@value
            global_matrices[i]=value
            return value
        y_rows=np.array([matrix(i)[1] for i in skin["joints"]])
        ys=np.sum(np.einsum("nki,nki->nk",y_rows[indices],skin_local)*weights,axis=1)
        # Ограничиваем проникновение в плоскость пола, в том числе
        # у объёмных пластин и плаща. Пластина не заменяет опорную стопу.
        floor_correction=max(0.,.012-float(ys.min()))
        move[ids["Pelvis"],1]+=floor_correction
        # Поиском по геометрии поднимается таз, а не отрывается передняя
        # подошва: после поправки доводим бедро и голень до опоры в плоскости YZ.
        pin=eased(time,.47,.68)*(1-eased(time,1.06,1.25))
        if pin>0:
            upper=trans[ids["Left_Leg_Shin"]][1:]
            lower=trans[ids["Left_Foot"]][1:]
            upper_len=np.linalg.norm(upper)
            lower_len=np.linalg.norm(lower)
            root=(move[ids["Pelvis"]]+hip)[1:]
            target=planted[1:].copy()
            target[0]-=.017
            aim=target-root
            ray=aim/np.linalg.norm(aim)
            length=np.clip(np.linalg.norm(aim),abs(upper_len-lower_len)+.001,upper_len+lower_len-.001)
            advance=(upper_len**2+length**2-lower_len**2)/(2*length)
            lift=np.sqrt(max(0.,upper_len**2-advance**2))
            normal=np.array([ray[1],-ray[0]])
            knee=ray*advance+normal*lift
            ankle_vector=ray*length-knee
            def bend(rest_vector,goal_vector):
                return np.degrees(np.arctan2(goal_vector[1],goal_vector[0])
                                  -np.arctan2(rest_vector[1],rest_vector[0]))
            bind_thigh=-119*down-36*fall
            bind_shin=4*down+25*fall
            target_thigh=bend(upper,knee)
            target_shin=bend(lower,ankle_vector)
            shift=lambda a,b:(b-a+180)%360-180
            l_thigh=turn(bind_thigh+pin*shift(bind_thigh,target_thigh))
            l_shin=turn(bind_shin+pin*shift(bind_shin,target_shin))
            set_rot("Left_Leg",l_thigh)
            set_rot("Left_Leg_Shin",l_thigh.inv()*l_shin)
            set_rot("Left_Foot",l_shin.inv()*ankle)
        by_time.append(float(ys.min())+floor_correction)
        for name in ("Pelvis","Left_Leg","Left_Leg_Shin","Left_Foot","Right_Leg",
                     "Right_Leg_Shin","Right_Foot","Right_Foot_Toes","Spine_Lumbar",
                     "Torso","Neck","Head","Left_Arm","Left_Forearm","Right_Arm",
                     "Right_Forearm","Cloth_Cape_Upper","Cloth_Cape_Middle","Cloth_Cape_Hem","Cloth_Scarf"):
            tracks.setdefault((name,"rotation"),[]).append(local[ids[name]].as_quat())
        tracks.setdefault(("Pelvis","translation"),[]).append(move[ids["Pelvis"]].copy())

    clip={"name":"Death_Kneel","samplers":[],"channels":[]}
    ti=append(TIMES,"SCALAR")
    for (bone,path),values in tracks.items():
        clip["channels"].append({"sampler":len(clip["samplers"]),"target":{"node":ids[bone],"path":path}})
        clip["samplers"].append({"input":ti,"output":append(values,"VEC4" if path=="rotation" else "VEC3"),
                                  "interpolation":"LINEAR"})
    gltf["animations"]=[a for a in gltf["animations"] if a["name"]!=clip["name"]]+[clip]
    gltf["buffers"][0]["byteLength"]=len(binary)
    header=json.dumps(gltf,separators=(",",":")).encode()
    header+=b" "*(-len(header)%4)
    destination.write_bytes(struct.pack("<4sIIII",b"glTF",2,28+len(header)+len(binary),len(header),0x4E4F534A)
                            +header+struct.pack("<II",len(binary),0x004E4942)+binary)
    print(f"{len(TIMES)} frames; lowest body point {min(by_time):.3f}")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("source",type=Path)
    p.add_argument("destination",type=Path)
    args=p.parse_args()
    build(args.source,args.destination)
