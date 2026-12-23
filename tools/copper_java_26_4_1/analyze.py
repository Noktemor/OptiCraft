import re,json,collections,sys
labels,points=json.load(open('data.json'))
def parse(file):
 out=[[0]*64 for _ in points];frame=-1;seen=set()
 for line in open(file):
  if 'OCFRAME ' in line:
   t=int(line.split()[-1]);assert t==frame+1;frame=t
  if 'OCVAL ' in line:
   i,v=map(int,line.split()[-2:]);assert (frame,i) not in seen
   seen.add((frame,i));out[i][frame]=v
 assert frame==63
 assert all((f,i) in seen for i,(_,_,_,k) in enumerate(points) if k=='W' for f in range(64))
 return out
if __name__=='__main__':
 a,b=map(parse,sys.argv[1:3])
 for name in labels:
  ids=[i for i,(n,r,_,_) in enumerate(points) if n==name and r==0]
  diffs=[sum(a[i][t]!=b[i][t] for t in range(64) for i,(n,r,_,_) in enumerate(points) if n==name and r==rot) for rot in range(4)]
  print(name,diffs,*((''.join('%x'%v for v in w[i][:20])) for i in ids[:2] for w in (a,b)))
