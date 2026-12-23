from pathlib import Path
import re
root=Path('packs/check/data/check/function')
def steps():
 for l in (root/'tick.mcfunction').read_text().splitlines():
  ev=re.fullmatch(r'execute if score #t oct matches (\d+) run function check:(s\d+)',l)
  if not ev: continue
  for cmd in (root/(ev[2]+'.mcfunction')).read_text().splitlines():
   assert cmd.startswith('setblock ')
   yield str(int(ev[1])-48)+' '+cmd[9:]
Path('commands.txt').write_text('\n'.join(steps())+'\n')
