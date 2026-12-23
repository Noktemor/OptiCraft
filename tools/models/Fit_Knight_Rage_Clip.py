#!/usr/bin/env python3
"""Создаёт отдельный клип ярости из Attack_Slam; требует NumPy и SciPy."""
import argparse
import copy
import json
import struct
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation, Slerp


def build_rage(source: Path, destination: Path):
    if source.resolve() == destination.resolve():
        raise ValueError("Укажите отдельный выходной GLB.")
    data = source.read_bytes()
    json_size = struct.unpack_from("<I", data, 12)[0]
    scene = json.loads(data[20:20 + json_size])
    binary = bytearray(data[28 + json_size:])
    assert not any(clip["name"] == "Attack_Rage" for clip in scene["animations"])
    clip = copy.deepcopy(next(clip for clip in scene["animations"] if clip["name"] == "Attack_Slam"))
    clip["name"] = "Attack_Rage"
    # Поворот груди в сторону удара заводит левое лезвие перед корпусом.
    # Ноги и исходный клип топота/волны не меняются.
    torso = next(channel for channel in clip["channels"]
                 if scene["nodes"][channel["target"]["node"]]["name"] == "Torso"
                 and channel["target"]["path"] == "rotation")
    sampler = clip["samplers"][torso["sampler"]]

    def read(index, width):
        accessor = scene["accessors"][index]
        view = scene["bufferViews"][accessor["bufferView"]]
        offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        return np.ndarray((accessor["count"], width), "<f4", binary, offset,
                          (view.get("byteStride", width * 4), 4)).copy()

    def append(values, kind):
        raw = np.asarray(values, dtype="<f4").tobytes()
        binary.extend(b"\0" * ((-len(binary)) % 4))
        view = len(scene["bufferViews"])
        scene["bufferViews"].append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(raw)})
        binary.extend(raw)
        index = len(scene["accessors"])
        accessor = {"bufferView": view, "componentType": 5126, "type": kind, "count": len(values)}
        if kind == "SCALAR":
            accessor.update(min=[float(values[0])], max=[float(values[-1])])
        scene["accessors"].append(accessor)
        return index

    times = read(sampler["input"], 1).ravel()
    old_rotation = Slerp(times, Rotation.from_quat(read(sampler["output"], 4)))
    key_times = np.unique(np.concatenate((times, np.linspace(times[0], times[-1], 82))).astype(np.float32))
    yaw_times = [0.0, .30, .50, .61, .73, .90, 1.14, 1.35]
    yaw_angles = [0., 10., 24., 37., 42., 28., 0., 0.]
    yaw = Rotation.from_euler("y", np.interp(key_times, yaw_times, yaw_angles)[:,None], degrees=True)
    rotations = (yaw * old_rotation(key_times)).as_quat()
    rotations[0] = old_rotation(times[0]).as_quat()
    rotations[-1] = old_rotation(times[-1]).as_quat()
    torso["sampler"] = len(clip["samplers"])
    clip["samplers"].append({"input": append(key_times, "SCALAR"),
                             "output": append(rotations, "VEC4"), "interpolation": "LINEAR"})
    scene["animations"].append(clip)
    scene["buffers"][0]["byteLength"] = len(binary)
    js = json.dumps(scene, separators=(",", ":")).encode()
    js += b" " * ((-len(js)) % 4)
    with destination.open("wb") as output:
        output.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(binary)))
        output.write(struct.pack("<II", len(js), 0x4E4F534A))
        output.write(js)
        output.write(struct.pack("<II", len(binary), 0x004E4942))
        output.write(binary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build_rage(args.source, args.output)
