from verify import *
import csv,html
from pathlib import Path
assert x==z and len(x)==64
assert a==parse('real2.log') and b==parse('optiA.log')
assert 'OCEND' in Path('repeat.log').read_text()
def ids(name,r):return [i for i,(n,f,*_) in enumerate(points) if n==name and f==r]
def diff(i):return [t for t in range(64) if a[i][t]!=b[i][t]]
with open('ticks.csv','w',encoding='utf-8-sig') as file:
 w=csv.writer(file);w.writerow(['schema','rotation_deg','channel','xyz','type','tick','java','opticraft','equal'])
 for i,(n,r,p,k) in enumerate(points):
  for t in range(64):w.writerow([n,r*90,i,' '.join(map(str,p)),k,t,a[i][t],b[i][t],int(a[i][t]==b[i][t])])
fail=[name for name in labels if any(diff(i) for r in range(4) for i in ids(name,r))]
assert set(fail)=={"bud","piston"} and sum(len(diff(i))for i in range(len(points)))==24
old=parse('baseline.log')
assert sum(u!=v for row,ref in zip(old,a) for u,v in zip(row,ref))==768
assert {n for i,(n,*_) in enumerate(points) if old[i]!=a[i]}==set(fail)|{'pair','pair2','subtract','divide'}
assert all(y[i]==b[i] for i,(n,*_) in enumerate(points) if n in fail)
out=['''<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>OptiCraft 0.14.23 · этап 205 и Java Edition 26.4.1</title>
<style>
body{font:16px/1.55 system-ui,sans-serif;background:#f5f5f0;color:#172e33;margin:auto;max-width:940px;padding:4vw}
header{color:#8c411e;font-weight:700}h1{font-size:clamp(28px,4vw,48px);line-height:1.12}h2{margin-top:30px}
details{padding:12px 16px;margin:8px 0;background:white;border:1px solid #d7dfdc;border-radius:9px}summary{cursor:pointer;font-weight:600}small{color:#4b6261}em{float:right;font-style:normal;color:#0c705c;margin-left:8px}em.bad{color:#ac391b}
svg{width:100%;display:block;min-width:510px}.scroll{overflow:auto}strong{color:#075b4c}
aside{padding:15px;background:#e3ebe6;border-left:4px solid #08776a}a{color:#075b4c}p{max-width:86ch}
</style><header>OPTICRAFT 0.14.23 · этап 205 &nbsp; / &nbsp; JAVA EDITION 26.4.1</header>
<h1>26 из 28 сценариев совпали по каждому тику</h1>
<p>В каждом сценарии проверены четыре поворота и 64 игровых тика. Из 9 984 пар значений совпали 9 960. На этапе 200 совпадали 22 схемы и 9 216 отсчётов. Теперь совпали оба порядка установки пары наблюдателей, делитель и схема вычитания. Это результат конкретного набора, а не оценка доли всех работающих построек.</p>
<aside>Каждую схему можно раскрыть. На диаграммах показана первая ориентация. Бирюзовый график обозначает Java Edition, синий — OptiCraft. Розовые полосы отмечают несовпавшие тики. Высота показывает состояние или уровень провода от 0 до 15.</aside>
<h2>Где есть различия</h2>''']
notes={'bud':'Квазисвязность работает. Видимое переключение основания поршня смещено на один отсчёт.','piston':'OptiCraft уже выполнил событие поршня, когда в Java команда только подала питание. Контроль до следующей команды даёт совпадение.'}
def plot(i):
 svg=['<div class="scroll"><svg viewBox="0 0 742 109" xmlns="http://www.w3.org/2000/svg">']
 for t in diff(i):svg.append(f'<rect x="{90+10*t}" y="4" width="10" height="82" fill="#ffe1da"/>')
 for t in range(0,64,8):svg.append(f'<path stroke="#cbd4d6" d="M{90+t*10} 4v82"/><text x="{90+t*10}" y="104" font-size="13">{t}</text>')
 for label,arr,col,y0 in [('Java',a[i],'#08786b',38),('OptiCraft',b[i],'#2353aa',82)]:
  d='M90 '+str(y0-29*arr[0]/(15 if points[i][3]=='W' else 1))
  for v in arr:d+=f' V{y0-29*v/(15 if points[i][3]=="W" else 1):.1f} h10'
  svg.append(f'<text x="0" y="{y0-6}" font-size="15" fill="{col}">{label}</text><path d="{d}" fill="none" stroke="{col}" stroke-width="2.6"/>')
 return ''.join(svg)+'</svg></div>'
for group in [fail,[n for n in labels if n not in fail]]:
 if group!=fail:out.append('<h2>Полное совпадение</h2>')
 for n in group:
  valid=sum(all(not diff(i) for i in ids(n,r)) for r in range(4))
  out.append(f'<details {"open" if n in ("bud","piston") else ""}><summary><em class="{"bad" if valid!=4 else ""}">{valid}/4</em>{labels[n]}</summary>')
  if n in notes:out.append('<p>'+notes[n]+'</p>')
  for i in ids(n,0):
   typ={'O':'Наблюдатель','W':'Сила сигнала','R':'Повторитель','M':'Фонарь','P':'Основание поршня','N':'Основание поршня','T':'Факел','L':'Лампа'}[points[i][3]]
   out.append(f'<small>{typ} · канал {i} · различий {len(diff(i))} из 64</small>'+plot(i))
  out.append('</details>')
out.append('''<h2>Как сравнивали</h2>
<p>Серверный GameTest Java Edition 26.4.1 запущен на OpenJDK 25.0.2. В OptiCraft использован Logic_Manager::step из версии 0.14.23 · этап 205 с тестовым миром и реестром свойств. Общий генератор задавал расположение, время и порядок правок. Сравнение повторено в чистом мире. Все 9 984 отсчёта каждой стороны воспроизвелись.</p>
<p>В Java выходы считывались функцией tick сразу после команд setblock. В OptiCraft состояние считывалось после вызова step. Номера тиков не сдвигались. У двух схем с обычными поршнями дополнительное считывание в Java перед следующими правками полностью совпало с OptiCraft. Их основной результат оставлен без поправки.</p>
<p>У липких поршней дополнительно сверены две клетки с камнем на тиках 14, 30, 46 и 62. Совпали все 64 проверки. Состояние движущегося блока между этими моментами отдельно не сравнивалось.</p>
<p>Набор охватывает базовые компоненты и небольшие цепи. Четыре задержки повторителя считаются четырьмя сценариями. Ручная установка, работа воронок с предметами, большие сортировщики, выгрузка чанков и физика летающих машин в эту серию не входили.</p></html>''')
Path('OptiCraft-vs-Java-26.4.1.html').write_text(''.join(out))
