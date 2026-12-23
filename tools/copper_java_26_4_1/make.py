from pathlib import Path
import json
from collections import defaultdict
blocks={'A':('air','Air'),'B':('stone','Stone'),'E':('redstone_block','Copper_Cell'),'W':('redstone_wire','Copper_Wire'),'O':('observer','Observer'),'P':('sticky_piston','Sticky_Piston'),'N':('piston','Piston'),'R':('repeater','Repeater'),'C':('comparator','Copper_Meter'),'M':('copper_bulb','Memory_Lantern'),'L':('redstone_lamp','Copper_Lamp'),'G':('glass','Glass'),'T':('redstone_torch','Signal_Clamp')}
base=48
root=Path('packs/check/data/check/function')
steps=defaultdict(list); watches=[];program=[];seq=[];labels={}
def begin(name,desc):
 global idx,current
 idx=len(labels);labels[name]=desc;current=name
def pos(x,z,y):
 dx,dz=[(x,z),(-z,x),(-x,-z),(z,-x)][rot]
 return (8+16*(idx%4)+dx,96+rot*12+y,8+16*(idx//4)+dz)
def addr(p):return ' '.join(map(str,p))
def put(t,x,z,k,y=0,d=0,m=0):
 p=pos(x,z,y);name,op=blocks[k]
 if k in 'RCWO' and k!='O':put(t,x,z,'B',y-1)
 if k in 'RCONP':
  face=(rot+d)%4
  direction=['east','south','west','north'][(face+2*(k in 'RC'))%4]
  name+='[facing='+direction+(',delay='+str(m+1) if k=='R' else ',mode=subtract' if k=='C' and m else '')+']'
  m=4*m+(face+1)%4
 if k=='T':m=3
 if k=='W':m=64  # Native metadata for a Java command placing unconnected floor dust (dot).
 steps[t].append('setblock '+addr(p)+' minecraft:'+name)
 program.append((t,p,op,m))
def watch(x,z,k,y=0):
 num=len(watches);p=pos(x,z,y)
 state={'O':'observer[powered=true]','P':'sticky_piston[extended=true]','N':'piston[extended=true]','B':'stone','M':'copper_bulb[lit=true]','L':'redstone_lamp[lit=true]','R':'repeater[powered=true]','T':'redstone_torch[lit=true]'}
 if k=='W':
  for v in range(16):seq.append(f'execute if block {addr(p)} minecraft:redstone_wire[power={v}] run say OCVAL {num} {v}')
 else:seq.append(f'execute if block {addr(p)} minecraft:{state[k]} run say OCVAL {num} 1')
 watches.append((current,rot,p,k))
def pulse(x,z,duration,ts=(0,)):
 for t in ts:put(t,x,z,'E');put(t+duration,x,z,'A')
for rot in range(4):
 labels={}
 begin('pair','Два встречных наблюдателя')
 put(-24,0,0,'O');put(0,1,0,'O',d=2);watch(0,0,'O');watch(1,0,'O')
 begin('divide','Делитель на фонаре с памятью')
 put(-24,0,0,'O');put(-8,-1,0,'M');put(0,1,0,'O',d=2);watch(-1,0,'M')
 begin('feedback','Один наблюдатель с обратной связью')
 put(-9,0,0,'O')
 for x,z in [(-1,0),(-1,1),(0,1),(1,1)]:put(-9,x,z,'W')
 put(0,1,0,'W');watch(0,0,'O');watch(1,0,'W')
 begin('subtract','Генератор на вычитании')
 put(-9,0,0,'C',m=1)
 for x,z in [(1,0),(1,1),(0,1)]:put(-9,x,z,'W')
 put(0,-1,0,'E');put(48,-1,0,'A');watch(1,0,'W');watch(0,1,'W')
 begin('extend','Удлинитель на двух компараторах')
 put(-15,0,0,'C');put(-15,0,1,'C',d=2)
 for x in [-1,1]:
  for z in [0,1]:put(-15,x,z,'W')
 put(-10,-2,0,'E');put(0,-2,0,'A');watch(1,0,'W');watch(-1,1,'W')
 for i in range(4):
  begin('delay'+str(i+1),'Повторитель, задержка '+str(2*i+2)+' игровых тиков')
  put(-9,0,0,'R',m=i);pulse(-1,0,1,[0,20,40]);watch(0,0,'R')
 begin('lock','Боковая блокировка повторителя')
 put(-9,0,0,'R');put(-9,0,1,'R',d=3)
 pulse(0,2,12,[0,24]);pulse(-1,0,24,[4]);watch(0,0,'R');watch(0,1,'R')
 begin('bulbs','Четырёхбитный счётчик')
 for x in range(-3,4,2):
  put(-9,x,0,'M');put(-9,x+1,0,'C');watch(x,0,'M')
 pulse(-4,0,2,[0,12,24,36,48,60])
 for i in range(2):
  begin('sticky'+str(i+1),['Липкий поршень, короткий импульс','Липкий поршень, длинный импульс'][i])
  put(-9,-1,0,'R',m=i);put(-9,0,0,'P');put(-9,1,0,'B');pulse(-2,0,1,[0,16,32,48]);watch(0,0,'P')
 begin('bud','Квазисвязность поршня')
 put(-9,0,0,'N');put(0,0,0,'E',2);put(7,0,1,'B');put(21,0,0,'A',2);put(30,0,1,'A');watch(0,0,'N')
 begin('lamp','Задержка отключения лампы')
 put(-9,0,0,'L');pulse(-1,0,3,[0,10,15,30,40]);watch(0,0,'L')
 begin('torch','Инвертор на факеле')
 put(-9,0,0,'B');put(-9,0,0,'T',1);put(-9,-1,0,'R')
 pulse(-2,0,6,[0,16,32,48]);watch(0,0,'T',1)
 begin('dust','Прямая линия провода')
 for x in range(-4,5):put(-9,x,0,'W')
 pulse(-5,0,6,[0,24,48]);watch(-4,0,'W');watch(4,0,'W')
 begin('relay','Сильное питание через блок')
 put(-9,-1,0,'R');put(-9,0,0,'B');put(-9,1,0,'L');pulse(-2,0,5,[0,18,36]);watch(1,0,'L')
 begin('zero','Короткий импульс за один тик')
 put(-9,0,0,'R');pulse(-1,0,0,[0,10,20]);watch(0,0,'R')
 begin('blink','Наблюдатель за краткой сменой блока')
 put(-9,0,0,'O');pulse(1,0,0,[0,9,18]);watch(0,0,'O')
 begin('weak','Медный накопитель через камень')
 put(-8,0,0,'B');put(-8,1,0,'L');pulse(-1,0,10,[0,20]);put(40,2,0,'E');watch(1,0,'L')
 begin('dust15','Затухание на 15-м и 16-м проводах')
 for x in range(-7,9):put(-8,x,0,'W')
 pulse(-8,0,9,[0,19,40]);watch(7,0,'W');watch(8,0,'W')
 begin('gate','Лампа после импульса короче тика')
 put(-8,0,0,'L');pulse(-1,0,0,[0,16,32]);watch(0,0,'L')
 begin('lampwire','Лампа после короткого импульса через провод')
 put(-8,0,0,'W');put(-8,1,0,'L');pulse(-1,0,0,[0,16,32]);watch(1,0,'L')
 begin('obswire','Наблюдатель за кратким импульсом провода')
 put(-24,0,0,'W');put(-20,0,1,'O',d=3);pulse(-1,0,0,[0,16,32]);watch(0,1,'O')
 begin('pair2','Генератор из встречных наблюдателей, второй установлен первым')
 put(-24,1,0,'O',d=2);put(0,0,0,'O');watch(0,0,'O');watch(1,0,'O')
 begin('locked','Заморозка включённого повторителя')
 put(-12,0,0,'R');put(-12,0,1,'R',d=3);put(-10,-1,0,'E');put(0,0,2,'E');put(10,-1,0,'A');put(25,0,2,'A');watch(0,0,'R')
 begin('piston','Прямой вход поршня')
 put(-8,0,0,'N');pulse(-1,0,10,[0,28]);watch(0,0,'N')
for t,cmds in steps.items():(root/f's{t+base}.mcfunction').write_text('\n'.join(cmds)+'\n')
(root/'sample.mcfunction').write_text('\n'.join(seq)+'\n')
lines=['scoreboard objectives add oct dummy','scoreboard players add #t oct 1','execute if score #t oct matches 1 run forceload add 0 0 79 127']
for t in sorted(steps):lines.append(f'execute if score #t oct matches {base+t} run function check:s{base+t}')
for i,(_,_,p,k) in enumerate(watches):
 name=blocks[k][0]
 lines.append(f'execute if score #t oct matches 112 unless block {addr(p)} minecraft:{name} run say MISSING {i}')
for t in range(64):lines.append(f'execute if score #t oct matches {base+t} run say OCFRAME {t}')
lines+=['execute if score #t oct matches 48..111 run function check:sample','execute if score #t oct matches 112 run say OCEND']
(root/'tick.mcfunction').write_text('\n'.join(lines)+'\n')
Path('data.json').write_text(json.dumps([labels,watches],ensure_ascii=False))
Path('stim.txt').write_text(''.join(f'{t} {addr(p)} {k} {m}\n' for t,p,k,m in sorted(program,key=lambda row:row[0])))
Path('read.txt').write_text(''.join(f'{addr(p)} {k}\n' for _,_,p,k in watches))
print(len(labels),len(watches))
