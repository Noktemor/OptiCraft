from analyze import *
from pathlib import Path
f=Path('packs/check/data/check/function/tick.mcfunction')
s=f.read_text().splitlines()
lines=[]
for i,(name,r,(x,y,z),k) in enumerate(points):
 if name in ['sticky1','sticky2']:
  dx,dz=[(1,0),(0,1),(-1,0),(0,-1)][r]
  for t in (14,30,46,62):
   for distance in (1,2):
    for value,block in enumerate(('air','stone')):
     lines.append(f'execute if score #t oct matches {t+48} if block {x+distance*dx} {y} {z+distance*dz} minecraft:{block} run say PAYLOAD {i} {t} {distance} {value}')
 if name in ['bud','piston']:
  lines.append(f'execute if score #t oct matches 49..112 if block {x} {y} {z} minecraft:piston[extended=true] run say BEFORE {i}')
s[3:3]=lines
f.write_text('\n'.join(s)+'\n')
