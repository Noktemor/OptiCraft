#!/usr/bin/env python3
"""Power five real actuators and verify assembled guardians across a checkpoint."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time

here = Path(__file__).resolve().parent
repo = here/"OptiCraft" if (here/"OptiCraft").is_dir() else here.parents[1]
sys.path.insert(0,str(repo/"tools"))
from run_portal_restart_smoke import SRC, await_log, checkpoint, send

def run(binary,probe,root):
    (root/"assets").symlink_to(SRC/"assets",target_is_directory=True)
    subprocess.run([probe,"setup",root/"worlds/autotest"],cwd=SRC,check=True)
    (root/"options.txt").write_text(
        "render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\n")
    env=dict(os.environ, OPTICRAFT_RENDERER="opengl",OPTICRAFT_TEST_OPEN_WORLD="autotest",
             OPTICRAFT_AUTOSAVE_SECONDS="120",OPTICRAFT_ASYNC_GL_PRESENT="0",
             OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0",OPTICRAFT_CMDFILE=str(root/"commands.txt"),
             OPTICRAFT_EXIT_REQUEST=str(root/"exit.flag"))
    env.pop("OPTICRAFT_AUTOSTART",None)
    log=root/"guardian.log"
    with log.open("w") as output, subprocess.Popen([binary],cwd=root,env=env,
            stdout=output,stderr=subprocess.STDOUT) as proc:
        def commands(*lines):
            until=time.monotonic()+45
            while (root/"commands.txt").exists() and time.monotonic()<until:
                time.sleep(.05)
            assert not (root/"commands.txt").exists(),log
            send(root,lines)
        try:
            await_log(proc,log,"Primary renderer: OpenGL")
            commands(*(f"setblock {x} {y+1} 10 Copper_Cell"
                       for x,y in ((7,148),(12,148),(17,149),(21,148),(25,148))))
            await_log(proc,log,"Placed Copper Cell at 25 149 10")
            await_log(proc,log,"[Snow Guardian] Dispensed")
            until=time.monotonic()+55
            while time.monotonic()<until:
                if log.read_text(errors="replace").count("[Golem] Dispensed")==2:
                    break
                time.sleep(.2)
            else:
                raise AssertionError(log.read_text(errors="replace")[-4500:])
            time.sleep(2)
            (root/"exit.flag").touch()
            assert proc.wait(timeout=95)==0,log
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    assert "Close world: checkpoint confirmed" in log.read_text(errors="replace"),log
    saved=checkpoint(root)
    subprocess.run([probe,"verify",saved],cwd=SRC,check=True)
    rows=[shlex.split(row) for row in (saved/"villagers.txt").read_text().splitlines()]
    built=sorted((round(float(row[5]),2),int(row[6]),float(row[7]),int(row[10]))
                 for row in rows if row[0]=="G" and len(row)==11)
    assert built==[(8.5,146,10.5,2),(13.61,146,10.5,1),(17.5,146,10.5,1)],built
    print("PASS exactly three built guardians in the committed village snapshot.")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary",type=lambda path:Path(path).resolve())
    p.add_argument("probe",type=lambda path:Path(path).resolve())
    o=p.parse_args()
    tmp=Path(tempfile.mkdtemp(prefix="opticraft-guardian52-"))
    print(f"Log and checkpoint: {tmp}",flush=True)
    run(o.binary,o.probe,tmp)
