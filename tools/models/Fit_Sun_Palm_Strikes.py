#!/usr/bin/env python3
"""Опускает рабочую руку Солнца в уровень игрока. Нужны NumPy и SciPy."""
import argparse
import json
import struct
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation, Slerp

STRIKES = {
    "Sun_Crown_Dance": {"Right_Arm": (1.06, 1.82), "Left_Arm": (1.44,), "Torso": (1.06, 1.44, 1.82)},
    "Sun_Delayed_Palm": {"Left_Arm": (1.33,), "Torso": (1.33,)},
}

def fit(source, destination):
    raw = source.read_bytes()
    json_size, json_type = struct.unpack_from("<II", raw, 12)
    if raw[:4] != b"glTF" or json_type != 0x4E4F534A:
        raise ValueError("Ожидался GLB")
    gltf = json.loads(raw[20:20 + json_size])
    binary_size, binary_type = struct.unpack_from("<II", raw, 20 + json_size)
    binary = bytearray(raw[28 + json_size:28 + json_size + binary_size])
    nodes = gltf["nodes"]
    parent = {child: i for i, node in enumerate(nodes) for child in node.get("children", [])}

    def accessor(index):
        acc = gltf["accessors"][index]
        view = gltf["bufferViews"][acc["bufferView"]]
        width = {"SCALAR": 1, "VEC4": 4}[acc["type"]]
        start = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        assert acc["componentType"] == 5126 and view.get("byteStride", width*4) == width*4
        return np.frombuffer(binary, dtype="<f4", count=acc["count"]*width, offset=start).reshape(-1, width).copy()

    def append(values, value_type):
        values = np.asarray(values, dtype="<f4")
        offset = len(binary)
        binary.extend(values.tobytes())
        views = gltf["bufferViews"]
        index = len(views)
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": values.nbytes})
        entry = {"bufferView": index, "componentType": 5126, "count": len(values), "type": value_type}
        if value_type == "SCALAR":
            entry.update(min=[float(values.min())], max=[float(values.max())])
        gltf["accessors"].append(entry)
        return len(gltf["accessors"])-1

    for clip in gltf["animations"]:
        accents = STRIKES.get(clip["name"])
        if not accents:
            continue
        rotation_tracks = {}
        for channel in clip["channels"]:
            if channel["target"]["path"] != "rotation":
                continue
            node_id = channel["target"]["node"]
            sampler = clip["samplers"][channel["sampler"]]
            times = accessor(sampler["input"]).ravel()
            rotations = Rotation.from_quat(accessor(sampler["output"]))
            rotation_tracks[node_id] = (times, Slerp(times, rotations), sampler)

        def local(node_id, time):
            if node_id not in rotation_tracks:
                return Rotation.from_quat(nodes[node_id].get("rotation", [0,0,0,1]))
            times, interpolate, _ = rotation_tracks[node_id]
            return interpolate(float(np.clip(time, times[0], times[-1])))

        def world(node_id, time):
            pose = local(node_id, time)
            return world(parent[node_id], time) * pose if node_id in parent else pose

        for node_id, (times, _, sampler) in rotation_tracks.items():
            strikes = accents.get(nodes[node_id]["name"])
            if not strikes:
                continue
            # Дробим только дугу плеча, добавляя контрольные кадры до и после
            # удара. Обратный переход не меняет позу подготовки и восстановления.
            precise = np.unique(np.concatenate([times, [peak+offset for peak in strikes
                for offset in (-.29,-.20,-.12,-.055,0,.06,.13,.22,.29)]]).astype("<f4"))
            result = []
            for time in precise:
                weight = max(0.0, 1.0-min(abs(float(time)-peak) for peak in strikes)/.29)
                weight = weight*weight*(3.0-2.0*weight)
                pivot = world(parent[node_id], time)
                angle = .83 if nodes[node_id]["name"] == "Torso" else (.60 if clip["name"] == "Sun_Crown_Dance" else .43)
                downward = Rotation.from_rotvec([weight*angle,0,0])
                result.append((pivot.inv()*downward*pivot*local(node_id,time)).as_quat())
            sampler["input"] = append(precise, "SCALAR")
            sampler["output"] = append(result, "VEC4")

    gltf["buffers"][0]["byteLength"] = len(binary)
    header = json.dumps(gltf, ensure_ascii=False, separators=(",", ":")).encode()
    header += b" "*(-len(header)%4)
    destination.write_bytes(struct.pack("<4sIIII", b"glTF",2,28+len(header)+len(binary),len(header),json_type)
        +header+struct.pack("<II",len(binary),binary_type)+binary)

if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("destination",type=Path)
    args=parser.parse_args()
    fit(args.source,args.destination)
