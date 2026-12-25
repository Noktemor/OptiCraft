#!/usr/bin/env python3
"""Real renderer capture of two independent wall compasses and their saved state."""
from pathlib import Path
import os, re, subprocess, sys,time
from PIL import Image
repo=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(repo/"tools"))
from run_portal_restart_smoke import await_log,checkpoint,send
binary,fixture,root=map(lambda s:Path(s).resolve(),sys.argv[1:4])
backend=sys.argv[4]
root.mkdir();(root/"assets").symlink_to(binary.parent/"assets",target_is_directory=True)
world=root/"worlds/autotest"
subprocess.run([fixture,world,"create"],cwd=binary.parent,check=True)
original=(world/"item_frames_superflat.txt").read_bytes()
(root/"options.txt").write_text("render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\ngui_scale=3\naudio_volume=0\n")
env=dict(os.environ,OPTICRAFT_RENDERER=backend,OPTICRAFT_TEST_OPEN_WORLD="autotest",
    OPTICRAFT_EXIT_REQUEST=str(root/"exit.flag"),OPTICRAFT_CMDFILE=str(root/"commands.txt"),
    OPTICRAFT_VULKAN_ALLOW_SOFTWARE="1",OPTICRAFT_ORGASM_FAR_HORIZON="0",ALSOFT_DRIVERS="null")
env.pop("OPTICRAFT_AUTOSTART",None)
if backend=="opengl":env.update(OPTICRAFT_ASYNC_GL_PRESENT="0",OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0")
log=root/"game.log"
with log.open("w") as output,subprocess.Popen([binary],cwd=root,env=env,stdout=output,stderr=subprocess.STDOUT) as proc:
    try:
        await_log(proc,log,"Game initialized successfully",timeout=120)
        send(root,["testforblock 6 67 8 Stone"])
        await_log(proc,log,"Matched Stone",timeout=90)
        deadline=time.monotonic()+150
        while time.monotonic()<deadline and proc.poll() is None:
            rows=re.findall(r"FPS: (\d+)[^\n]*?meshes ready/nonzero/waiting/old/publish (\d+)/(\d+)/",log.read_text(errors="replace"))
            if backend=="vulkan" and len(rows)>=2 and all(int(fps)>=3 and int(visible)>=1 for fps,_,visible in rows[-2:]): break
            if backend=="opengl" and len(re.findall(r"FPS: (\d+)",log.read_text(errors="replace")))>=3: break
            time.sleep(.2)
        else:raise RuntimeError("renderer did not reach loaded view")
        time.sleep(2)
        tree=subprocess.check_output(["xwininfo","-root","-tree"],text=True)
        window=next(line.split()[0] for line in tree.splitlines() if '"OptiCraft"' in line)
        subprocess.run(["import","-window",window,str(root/"wall.png")],check=True,timeout=15)
        (root/"exit.flag").touch();assert proc.wait(timeout=95)==0
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
assert "Close world: checkpoint confirmed" in log.read_text(errors="replace")
saved=checkpoint(root)
assert (saved/"item_frames_superflat.txt").read_bytes()==original
subprocess.run([fixture,saved,"verify"],cwd=binary.parent,check=True)
# Fixed 960x540 test camera. Compare each cyan needle centroid with
# its own dark compass face, rather than screen center or another frame.
# Neutral UVs contain no cyan. An uncompensated 135-degree rotation points
# away from spawn and fails the right-hand check.
def verify_needles(path):
    im=Image.open(path).convert("RGB")
    assert im.size==(960,540),im.size
    for (lo,hi),sign in [((340,490),1),((790,950),-1)]:
        face=[];needle=[]
        for y in range(15,145):
            for x in range(lo,hi):
                r,g,b=im.getpixel((x,y))
                if g>r+1 and b>r and g>b and g<36:face.append((x,y))
                if g-r>=25 and b-r>=15:needle.append((x,y))
        assert len(face)>500 and len(needle)>40,(len(face),len(needle))
        avg=lambda points,axis:sum(p[axis] for p in points)/len(points)
        dx=avg(needle,0)-avg(face,0);dy=avg(needle,1)-avg(face,1)
        assert sign*dx>1 and dy<-3,(sign,dx,dy)
        print(f"Needle {sign:+}: {len(needle)} pixels; relative to dial {dx:+.2f},{dy:+.2f}")
verify_needles(root/"wall.png")
print("PASS",backend,"wall compass capture, inward needles and save",flush=True)
