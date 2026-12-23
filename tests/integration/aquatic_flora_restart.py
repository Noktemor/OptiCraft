"""Two game sessions with real fluid ticks: create with GL, checkpoint, reopen with Vulkan.
Run under an X display: python aquatic_flora_restart.py path/to/OptiCraft fresh_dir."""
from pathlib import Path
import os, sys, time, subprocess as S
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"tools"))
from run_portal_restart_smoke import await_log, send
exe=Path(sys.argv[1]).resolve();root=Path(sys.argv[2]).resolve();root.mkdir(exist_ok=False)
(root/"assets").symlink_to(exe.parent/"assets",target_is_directory=True)
(root/"options.txt").write_text("render_distance=2\nvertical_distance=1\nmeshlet_renderer=0\nminimap_enabled=0\nlanguage=en\n")
names=("Kelp","Sea Grass","Brain Coral","Branch Coral","Tube Coral","Coral Fan","Sea Anemone")
for first,api in ((True,"OpenGL"),(False,"Vulkan")):
 log=root/(api+".log"); stop=root/"exit.flag";stop.unlink(missing_ok=True)
 env=dict(os.environ,OPTICRAFT_RENDERER=api.lower(),OPTICRAFT_TEST_SEED="31237",OPTICRAFT_TEST_DIMENSION="superflat",OPTICRAFT_CMDFILE=str(root/"commands.txt"),OPTICRAFT_EXIT_REQUEST=str(stop),OPTICRAFT_MESH_LOADING_WARM="0")
 env["OPTICRAFT_AUTOSTART" if first else "OPTICRAFT_TEST_OPEN_WORLD"]="creative" if first else "autotest"
 with log.open("w") as out,S.Popen([exe],cwd=root,env=env,stdout=out,stderr=S.STDOUT) as p:
  try:
   await_log(p,log,"Primary renderer: "+api)
   send(root,["tp 9.5 15 9.5"]);await_log(p,log,"Teleported to");time.sleep(2)
   if first:
    commands=[]
    for x,name in enumerate(names,6):
     commands+= [f"setblock {x} 11 6 Stone",f"setblock {x} 12 6 {name.replace(' ','_')}",f"setblock {x} 13 6 Water"]
    send(root,commands);await_log(p,log,"Placed Water at 12 13 6")
   # Terrestrial XStyle is a control to prove the simulation has actually advanced.
   send(root,["setblock 13 11 6 Stone","setblock 13 12 6 Tall_Grass","setblock 13 13 6 Water"])
   until=time.monotonic()+45
   while time.monotonic()<until:
    time.sleep(.5)
    if (root/"commands.txt").exists():continue
    send(root,["testforblock 13 12 6 Water"])
    if "Matched Water" in log.read_text(errors="replace"):break
   else: raise AssertionError("fluid did not flush control")
   while (root/"commands.txt").exists():time.sleep(.1)
   send(root,[f"testforblock {x} 12 6 {n.replace(' ','_')}" for x,n in enumerate(names,6)])
   await_log(p,log,"Matched Sea Anemone");text=log.read_text(errors="replace")
   assert all("Matched "+n in text for n in names)
   stop.touch();assert p.wait(90)==0;assert "Close world: checkpoint confirmed" in log.read_text(errors="replace")
   print(f"PASS {api}: actual game fluid control flushed, all seven species live; checkpoint confirmed",flush=True)
  finally:
   if p.poll() is None:p.kill();p.wait()
