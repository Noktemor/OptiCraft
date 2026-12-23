#!/usr/bin/env python3
"""Power four real dispensers in OpenGL and verify the saved target and inventory."""
import argparse
import os
from pathlib import Path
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
    log=root/"dispenser.log"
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
            commands(*(f"setblock {x} 8 10 Copper_Cell" for x in (8,13,18,23)))
            await_log(proc,log,"Placed Copper Cell at 23 8 10")
            until=time.monotonic()+55
            while time.monotonic()<until:
                commands("testforblock 15 8 10 Mud")
                time.sleep(.35)
                if "Matched Mud" in log.read_text(errors="replace"):
                    break
            else:
                raise AssertionError(log.read_text(errors="replace")[-3000:])
            # The four sources fired on the same edge. Allow coalesced
            # transactions and checkpoint the exact saved cells.
            time.sleep(1)
            (root/"exit.flag").touch()
            assert proc.wait(timeout=95)==0,log
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    assert "Close world: checkpoint confirmed" in log.read_text(errors="replace"),log
    subprocess.run([probe,"verify",checkpoint(root)],cwd=SRC,check=True)

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary",type=lambda path:Path(path).resolve())
    p.add_argument("probe",type=lambda path:Path(path).resolve())
    o=p.parse_args()
    tmp=Path(tempfile.mkdtemp(prefix="opticraft-flask47-"))
    print(f"Log and checkpoint: {tmp}",flush=True)
    run(o.binary,o.probe,tmp)
