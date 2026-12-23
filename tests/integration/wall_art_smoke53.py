#!/usr/bin/env python3
"""OpenGL test with real X11 input. Start a non-shared Xvfb display first."""
import argparse
import ctypes as c
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

here=Path(__file__).resolve().parent
repo=here/"OptiCraft" if (here/"OptiCraft").is_dir() else here.parents[1]
sys.path.insert(0,str(repo/"tools"))
from run_portal_restart_smoke import SRC,await_log,checkpoint,send

def x11_input():
    x=c.CDLL("libX11.so.6"); xt=c.CDLL("libXtst.so.6")
    x.XOpenDisplay.argtypes=[c.c_char_p];x.XOpenDisplay.restype=c.c_void_p
    x.XCloseDisplay.argtypes=[c.c_void_p]
    x.XKeycodeToKeysym.argtypes=[c.c_void_p,c.c_uint,c.c_int];x.XKeycodeToKeysym.restype=c.c_ulong
    x.XKeysymToKeycode.argtypes=[c.c_void_p,c.c_ulong];x.XKeysymToKeycode.restype=c.c_uint
    x.XDefaultRootWindow.argtypes=[c.c_void_p];x.XDefaultRootWindow.restype=c.c_ulong
    x.XQueryTree.argtypes=[c.c_void_p,c.c_ulong,c.POINTER(c.c_ulong),c.POINTER(c.c_ulong),c.POINTER(c.POINTER(c.c_ulong)),c.POINTER(c.c_uint)]
    x.XFree.argtypes=[c.c_void_p]
    x.XFetchName.argtypes=[c.c_void_p,c.c_ulong,c.POINTER(c.c_void_p)]
    x.XSetInputFocus.argtypes=[c.c_void_p,c.c_ulong,c.c_int,c.c_ulong]
    x.XSync.argtypes=[c.c_void_p,c.c_int]
    xt.XTestFakeButtonEvent.argtypes=[c.c_void_p,c.c_uint,c.c_int,c.c_ulong]
    xt.XTestFakeKeyEvent.argtypes=xt.XTestFakeButtonEvent.argtypes
    d=x.XOpenDisplay(None);assert d
    root=x.XDefaultRootWindow(d)
    r=c.c_ulong();p=c.c_ulong();children=c.POINTER(c.c_ulong)();count=c.c_uint()
    assert x.XQueryTree(d,root,c.byref(r),c.byref(p),c.byref(children),c.byref(count))
    window=None
    for i in range(count.value):
        ident=children[i];name=c.c_void_p()
        if x.XFetchName(d,ident,c.byref(name)) and name:
            title=c.string_at(name)
            x.XFree(name)
            if b"OptiCraft" in title:window=ident
    x.XFree(children)
    assert window,"No OptiCraft window on the test display"
    x.XSetInputFocus(d,window,1,0);x.XSync(d,0)
    def press(button=None,key=None):
        if button is None:
            control=xt.XTestFakeKeyEvent
            code=x.XKeysymToKeycode(d,ord(key));assert code
        else:
            control=xt.XTestFakeButtonEvent
            code=button
        assert control(d,code,1,0)
        x.XSync(d,0)
        time.sleep(.11)
        assert control(d,code,0,0)
        x.XSync(d,0)
        time.sleep(.12)
    return press,lambda:x.XCloseDisplay(d)

def run(binary,proof,root):
    (root/"assets").symlink_to(SRC/"assets",target_is_directory=True)
    subprocess.run([proof,root/"worlds/autotest"],cwd=SRC,check=True)
    (root/"options.txt").write_text("render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\n")
    env=dict(os.environ,OPTICRAFT_RENDERER="opengl",OPTICRAFT_TEST_OPEN_WORLD="autotest",
        OPTICRAFT_AUTOSAVE_SECONDS="120",OPTICRAFT_ASYNC_GL_PRESENT="0",
        OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0",OPTICRAFT_CMDFILE=str(root/"commands.txt"),
        OPTICRAFT_EXIT_REQUEST=str(root/"exit.flag"))
    env.pop("OPTICRAFT_AUTOSTART",None)
    log=root/"wall-art.log"
    with log.open("w") as output,subprocess.Popen([binary],cwd=root,env=env,
            stdout=output,stderr=subprocess.STDOUT) as proc:
        close=None
        try:
            await_log(proc,log,"Primary renderer: OpenGL")
            send(root,["testforblock 10 8 11 Stone"])
            await_log(proc,log,"Matched Stone")
            await_log(proc,log,"[FPSCOUNTER]",timeout=100)
            time.sleep(1)
            press,close=x11_input()
            press(button=3)
            await_log(proc,log,"[Wall Art] Placed",timeout=20)
            press(key="2")
            press(button=3)
            await_log(proc,log,"[Wall Art] Changed motif",timeout=20)
            send(root,["setblock 11 8 11 Air"])
            await_log(proc,log,"[Frame] Detached",timeout=20)
            (root/"exit.flag").touch()
            assert proc.wait(timeout=95)==0,log
        finally:
            if close:close()
            if proc.poll() is None:
                proc.kill();proc.wait()
    assert "Close world: checkpoint confirmed" in log.read_text(errors="replace"),log
    saved=checkpoint(root)
    rows=(saved/"item_frames_superflat.txt").read_text().splitlines()
    assert rows[:2]==["OPTICRAFT_ITEM_FRAMES 2","2"],rows
    assert set(rows[2:])=={"10 8 11 2 0 2 -","13 8 11 2 0 0 -"},rows
    inventory=(saved/"inventory.txt").read_text().splitlines()
    assert "h 0 1176 1" in inventory,inventory
    subprocess.run([proof,"verify",saved],cwd=SRC,check=True)
    print("PASS live mount/cycle, one inventory cost, break support once, retained frame and art saved.")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary",type=lambda x:Path(x).resolve())
    p.add_argument("proof",type=lambda x:Path(x).resolve())
    o=p.parse_args()
    tmp=Path(tempfile.mkdtemp(prefix="opticraft-wall-art53-"))
    print(f"Log and checkpoint: {tmp}",flush=True)
    run(o.binary,o.proof,tmp)
