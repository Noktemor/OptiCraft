#!/usr/bin/env python3
"""Exercise GPU publication and audited CPU promotion in the actual game.

Run from a fresh temporary world; saves and options in the user's cwd are untouched.
Requires a display or --xvfb PATH. --software explicitly permits Mesa CPU Vulkan.
CPU procedural regeneration is compiled only into the GPU parity configuration.
"""
import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import time

root=Path(__file__).resolve().parents[2]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build',type=Path,default=root/'cmake-build-gpu-parity-intel')
parser.add_argument('--output',type=Path,required=True,help='New, empty evidence directory')
parser.add_argument('--xvfb',type=Path)
parser.add_argument('--display',default=':97')
parser.add_argument('--software',action='store_true')
parser.add_argument('--timeout',type=int,default=600)
parser.add_argument('--handoffs',type=int,default=2)
parser.add_argument('--start-position',type=int,nargs=3,metavar=('X','Y','Z'))
parser.add_argument('--dimension',default='overworld',choices=['overworld','nether','end','flat_test','void_test','superflat','single_biome','single_islands'])
parser.add_argument('--target-chunk',type=int,nargs=3,metavar=('X','Y','Z'))
args=parser.parse_args()
build=args.build.resolve();out=args.output.resolve()
commands=subprocess.check_output(['ninja','-t','commands','OptiCraft'],cwd=build,text=True)
if '-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1' not in commands:
 parser.error('The game must be built with the GPU parity profile (OPTICRAFT_WORLDGEN_PARITY_AUDIT=ON, non-Release).')

out.mkdir(parents=True,exist_ok=False)
if args.handoffs<1:parser.error('--handoffs must be positive')
env=os.environ.copy();server=None;game=None
summary={'dimension':args.dimension,'start_position':args.start_position,'target_chunk':args.target_chunk,'success':False,'backend':None,'published':[],'audited':[],'committed':[]}
publication=re.compile(r'Worldgen GPU publication chunk=(-?\d+),(-?\d+),(-?\d+)')
audit=re.compile(r'Worldgen GPU audit dimension='+re.escape(args.dimension)+r' chunk=(-?\d+),(-?\d+),(-?\d+) block_mismatches=(\d+) metadata_mismatches=(\d+)')
committed=re.compile(r'Worldgen GPU->CPU committed chunk=(-?\d+),(-?\d+),(-?\d+)')
try:
 if args.xvfb:
  env['DISPLAY']=args.display
  with (out/'xvfb.log').open('w') as stream:
   server=subprocess.Popen([str(args.xvfb.resolve()),args.display,'-screen','0','1280x720x24','-nolisten','tcp','-ac'],stdout=stream,stderr=subprocess.STDOUT,env=env)
  time.sleep(1)
  if server.poll() is not None:raise RuntimeError('Xvfb did not start')
 if not env.get('DISPLAY'):raise RuntimeError('Set DISPLAY or use --xvfb')
 if args.software:env['OPTICRAFT_VULKAN_ALLOW_SOFTWARE']='1'
 with tempfile.TemporaryDirectory(prefix='opticraft-game-handoff-') as directory:
  run=Path(directory);(run/'assets').symlink_to(build/'assets',target_is_directory=True)
  (run/'options.txt').write_text('render_distance=2\nvisual_render_distance=5\nvertical_distance=1\nflora_distance=2\nantialiasing=0\n')
  initial=[]
  if args.dimension!='overworld':initial.append('portal '+args.dimension)
  if args.start_position:
   x,y,z=args.start_position;initial.extend(['gamemode spectator',f'tp {x} {y} {z}'])
  if initial:(run/'cmd.txt').write_text('\n'.join(initial)+'\n')
  env.update(OPTICRAFT_AUTOSTART='creative',OPTICRAFT_CMDFILE=str(run/'cmd.txt'),OPTICRAFT_RENDERER='vulkan',OPTICRAFT_VULKAN_MAX_RESIDENT='512')
  log=out/'game.log'
  with log.open('w') as stream:game=subprocess.Popen([str(build/'OptiCraft')],cwd=run,env=env,stdout=stream,stderr=subprocess.STDOUT)
  start=time.monotonic();target=None;attempted=set()
  while time.monotonic()-start<args.timeout:
   text=log.read_text(errors='replace')
   match=re.search(r'Primary renderer: (.+)',text)
   if match:summary['backend']=match.group(1)
   if summary['backend']=='OpenGL':raise RuntimeError('Game fell back to OpenGL')
   if 'Vulkan worldgen CPU fallback:' in text:raise RuntimeError('Worldgen fell back to CPU')
   if 'Vulkan overlay CPU fallback:' in text:raise RuntimeError('Decoration overlay fell back to CPU')
   summary['published']=[list(map(int,m)) for m in publication.findall(text)]
   summary['audited']=[[int(x),int(y),int(z),int(b)+int(m)] for x,y,z,b,m in audit.findall(text)]
   summary['committed']=[list(map(int,m)) for m in committed.findall(text)]
   if any(record[3] for record in summary['audited']):raise RuntimeError('CPU/GPU promotion parity mismatch')
   passed={tuple(k) for k in summary['published']} & {tuple(k) for k in summary['committed']} & {tuple(k[:3]) for k in summary['audited'] if k[3]==0}
   if len(passed)>=args.handoffs and (not args.target_chunk or tuple(args.target_chunk) in passed):
    summary['success']=True;summary['elapsed_seconds']=round(time.monotonic()-start,2);break
   if target in passed:target=None
   if target is None:
    # Select an actually published source outside the current near zone.
    for key in summary['published']:
     candidate=tuple(key)
     if candidate in attempted or candidate in passed:continue
     if args.target_chunk and candidate!=tuple(args.target_chunk):continue
     target=candidate;attempted.add(target);x,y,z=target
     temp=run/'cmd.tmp';temp.write_text(f'gamemode spectator\ntp {x*32+16} {y*32+16} {z*32+16}\n');temp.replace(run/'cmd.txt')
     print('Approaching published GPU chunk',target,flush=True);break
   if game.poll() is not None:raise RuntimeError(f'Game exited: {game.returncode}')
   time.sleep(1)
  else:raise TimeoutError('Timed out waiting for audited game handoffs')
  if (run/'worlds/autotest/world.json').exists():summary['world']=json.loads((run/'worlds/autotest/world.json').read_text())
except Exception as error:
 summary['error']=str(error)
 raise
finally:
 if game and game.poll() is None:
  game.send_signal(signal.SIGINT)
  try:game.wait(timeout=20)
  except subprocess.TimeoutExpired:game.kill();game.wait()
 if server:server.terminate();server.wait(timeout=10)
 (out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
print(json.dumps(summary,indent=2))
