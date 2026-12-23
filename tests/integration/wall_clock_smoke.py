#!/usr/bin/env python3
"""Real X11 renderer, same save reopened; clock changes color but frame files don't."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from PIL import Image, ImageChops

src = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(src / "tools"))
from run_portal_restart_smoke import await_log, checkpoint, send, SRC


def run(args):
    root = args.root
    root.mkdir(parents=True, exist_ok=True)
    assets = root / "assets"
    if not assets.exists():
        assets.mkdir()
        for x in (src / "assets").iterdir():
            if x.name != "vulkan_shaders":
                (assets / x.name).symlink_to(x)
    if args.backend == "vulkan" and not (assets / "vulkan_shaders").exists():
        shader_path = args.binary.parent / "assets/vulkan_shaders"
        assert shader_path.is_dir(), shader_path
        (assets / "vulkan_shaders").symlink_to(shader_path)

    work = root / "worlds/autotest"
    if not (work / "world.json").exists():
        subprocess.run([args.fixture, work, "create"], cwd=SRC, check=True)
    stored = (checkpoint(root) if (work / ".world_tx/current").exists() else work)
    old_frame = (stored / "item_frames_superflat.txt").read_bytes()
    (root / "options.txt").write_text(
        "render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\ngui_scale=3\naudio_volume=0\n")
    (root/"exit.flag").unlink(missing_ok=True)
    (root/"commands.txt").unlink(missing_ok=True)
    env = dict(os.environ, OPTICRAFT_RENDERER=args.backend, OPTICRAFT_TEST_OPEN_WORLD="autotest",
               OPTICRAFT_CMDFILE=str(root/"commands.txt"), OPTICRAFT_EXIT_REQUEST=str(root/"exit.flag"),
               OPTICRAFT_VULKAN_ALLOW_SOFTWARE="1", ALSOFT_DRIVERS="null")
    env.pop("OPTICRAFT_AUTOSTART",None)
    if args.backend=="opengl":
        env.update(OPTICRAFT_ASYNC_GL_PRESENT="0",OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0")

    def grab(window, name):
        path = root/f"{args.tag}-{name}.png"
        subprocess.run(["import","-window",window,str(path)],check=True,timeout=15)
        return Image.open(path).convert("RGB")

    def diff_pixels(a, b, control=False):
        w,h=a.size
        mid_x,mid_y=w//2,h//2
        edges=(146,-74,359,90) if control else (-72,-92,72,75)
        x0,y0,x1,y1=edges
        box=(mid_x+x0,mid_y+y0,mid_x+x1,mid_y+y1)
        diff=ImageChops.difference(a.crop(box),b.crop(box))
        pixels=diff.get_flattened_data() if hasattr(diff,"get_flattened_data") else diff.getdata()
        return sum(max(px)>13 for px in pixels)

    log=root/f"{args.tag}.log"
    samples=[]
    with log.open("w") as output, subprocess.Popen([args.binary],cwd=root,env=env,stdout=output,
                                                   stderr=subprocess.STDOUT) as proc:
        try:
            await_log(proc,log,"Primary renderer: "+{"opengl":"OpenGL","vulkan":"Vulkan"}[args.backend])
            send(root,["testforblock 10 66 11 Stone"])
            await_log(proc,log,"Matched Stone",timeout=190)
            await_log(proc,log,"[FPSCOUNTER]",timeout=120)
            if args.backend=="vulkan":
                # Software Vulkan can acknowledge commands before presenting terrain.
                deadline=time.monotonic()+170
                while time.monotonic()<deadline and proc.poll() is None:
                    rows=re.findall(r"FPS: (\d+)[^\n]*?meshes ready/nonzero/waiting/old/publish (\d+)/(\d+)/",
                                    log.read_text(errors="replace"))
                    if len(rows)>=2 and all(int(fps)>=5 and int(visible)>=4 for fps,_,visible in rows[-2:]):
                        break
                    time.sleep(.2)
                else:
                    raise RuntimeError("Vulkan did not reach a stable loaded view")
            tree=subprocess.check_output(["xwininfo","-root","-tree"],text=True)
            window=next(line.split()[0] for line in tree.splitlines() if '"OptiCraft"' in line)
            for i,ticks in enumerate((6000,18000,6000)):
                start=len(log.read_text(errors="replace"))
                send(root,[f"time set {ticks}"])
                marker=f"/time set {ticks} -> ok"
                end=time.monotonic()+35
                while time.monotonic()<end and proc.poll() is None:
                    if marker in log.read_text(errors="replace")[start:]:
                        break
                    time.sleep(.08)
                else:
                    raise RuntimeError((marker,log.read_text(errors="replace")[-1800:]))
                time.sleep(2.5)
                samples.append(grab(window,str(i)))
            (root/"exit.flag").touch()
            assert proc.wait(timeout=95)==0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    assert "Close world: checkpoint confirmed" in log.read_text(errors="replace")
    saved=checkpoint(root)
    actual=(saved/"item_frames_superflat.txt").read_bytes()
    assert actual==old_frame, (hashlib.sha256(old_frame).hexdigest(),hashlib.sha256(actual).hexdigest())
    subprocess.run([args.fixture,saved,"verify"],cwd=SRC,check=True)
    changed=diff_pixels(samples[0],samples[1])
    repeated=diff_pixels(samples[0],samples[2])
    control=diff_pixels(samples[0],samples[1],control=True)
    print(f"{args.backend} {args.tag}: noon to midnight {changed}, repeated noon {repeated}, control {control}",flush=True)
    assert control<80 and repeated<80,(control,repeated)
    if args.baseline:
        assert changed<80,changed
    else:
        assert changed>250,changed


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for field in ("binary","fixture","root"):
        p.add_argument(field,type=lambda name:Path(name).resolve())
    p.add_argument("--backend",choices=("opengl","vulkan"),required=True)
    p.add_argument("--tag",required=True)
    p.add_argument("--baseline",action="store_true")
    run(p.parse_args())
