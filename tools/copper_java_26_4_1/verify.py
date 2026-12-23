from analyze import *
def extra(file):
 results={};fr=-1;before=[[0]*64 for _ in points]
 for l in open(file):
  if 'OCFRAME ' in l: fr=int(l.split()[-1])
  if 'BEFORE ' in l: before[int(l.split()[-1])][fr]=1
  if 'PAYLOAD ' in l:
   i,t,d,v=map(int,l.split()[-4:]);results[i,t,d]=v
  assert not 'MISSING ' in l
 return results,before
a,b=parse('repeat.log'),parse('opti.log')
print('Repeat Java',a==parse('real2.log'),'Opti',b==parse('optiA.log'))
x,y=extra('repeat.log');z,_=extra('opti.log')
print('payload',len(x),len(z),x==z)
for i,(n,r,p,k) in enumerate(points):
 if n in ('bud','piston'):print(i,n,sum(u!=v for u,v in zip(y[i],b[i])))
print(sum(u!=v for arr,arr2 in zip(a,b) for u,v in zip(arr,arr2)))
print('sub',a[5][44:54],b[5][44:54])
