#!/usr/bin/env python3
"""Verify the drawn compass pixels at opposite sides of spawn and on spawn."""
import os, re, subprocess, sys, tempfile, time
from pathlib import Path
from PIL import Image

repo = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(repo/"tools"))
from run_portal_restart_smoke import await_log, send

def run(binary, fixture, root):
    (root/"assets").symlink_to(repo/"assets",target_is_directory=True)
    subprocess.run([fixture,root/"worlds/autotest"],cwd=repo,check=True)
    (root/"options.txt").write_text("render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\ngui_scale=3\n")
    env=dict(os.environ,OPTICRAFT_RENDERER="opengl",OPTICRAFT_TEST_OPEN_WORLD="autotest",
             OPTICRAFT_ASYNC_GL_PRESENT="0",OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0",
             OPTICRAFT_CMDFILE=str(root/"commands.txt"), OPTICRAFT_EXIT_REQUEST=str(root/"exit.flag"))
    env.pop("OPTICRAFT_AUTOSTART",None)
    log=root/"game.log"
    with log.open("w") as out, subprocess.Popen([binary],cwd=root,env=env,stdout=out,stderr=subprocess.STDOUT) as proc:
        def frame(name):
            out=root/f"{name}.png"
            subprocess.run(["import","-window",window,str(out)],check=True)
            image=Image.open(out).convert("RGB")
            # bottom-left half of the HUD: there is only one item icon.
            w,h=image.size
            box=image.crop((int(.2*w),h-52,w//2,h-5))
            points=[(x,y) for y in range(box.height) for x in range(box.width)
                    if (lambda c: c[0]<120 and c[1]>160 and c[2]>135 and c[1]-c[0]>85)(box.getpixel((x,y)))]
            if not points:return None
            return sum(y for _,y in points)/len(points)
        try:
            await_log(proc,log,"Primary renderer: OpenGL")
            send(root,["time query"])
            await_log(proc,log,"[FPSCOUNTER]",timeout=140)
            wintext=subprocess.check_output(["xwininfo","-root","-tree"],text=True)
            window=next(re.search(r"0x[0-9a-f]+",r).group() for r in wintext.splitlines() if '"OptiCraft"' in r)
            time.sleep(2)
            first=frame("south")
            send(root,["tp 8 8 -4"])
            await_log(proc,log,"Teleported to 8 8 -4",timeout=30)
            time.sleep(2.5)
            other=frame("north")
            send(root,["tp 8 8 8"])
            await_log(proc,log,"Teleported to 8 8 8",timeout=30)
            time.sleep(2.5)
            neutral=frame("spawn")
            assert first is not None and other is not None and abs(first-other)>4,(first,other,neutral)
            assert neutral is None,(first,other,neutral)
            (root/"exit.flag").touch()
            assert proc.wait(timeout=95)==0
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
    print("PASS actual OpenGL HUD: compass turns across world spawn and stops on arrival.")

if __name__=="__main__":
    root=Path(tempfile.mkdtemp(prefix="opticraft-wayfarer58-"))
    print(root,flush=True)
    run(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve(),root)
