"""Build the game's original, periodic cloud-density mask. No third-party art."""
from pathlib import Path
import math
from PIL import Image

def lattice(x,y,seed):
    n=((x*374761393)^(y*668265263)^seed)&0xffffffff
    n=((n^(n>>13))*1274126177)&0xffffffff
    return (n^(n>>16))/4294967295.

def smooth(x):
    x=max(0.,min(1.,x))
    return x*x*(3.-2.*x)

def noise(u,v,nx,ny,seed):
    x,y=u*nx,v*ny
    i,j=math.floor(x),math.floor(y)
    fx,fy=smooth(x-i),smooth(y-j)
    a,b,c,d=(lattice((i+x)%nx,(j+y)%ny,seed) for x,y in ((0,0),(1,0),(0,1),(1,1)))
    return (a+(b-a)*fx)*(1.-fy)+(c+(d-c)*fx)*fy

def density(u,v):
    x=u+.215*(noise(u,v,3,4,1272)-.5)
    y=v+.185*(noise(u,v,3,4,8175)-.5)
    field=(.63*noise(x,y,5,5,14069)+.27*noise(x,y,10,10,17852)+
           .08*noise(x,y,20,20,5087)+.02*noise(x,y,40,40,20113))
    return smooth((field-.28)/.46)

if __name__=="__main__":
    path=Path(__file__).resolve().parents[2]/"assets/sky/cloud_density.png"
    w,h=256,128
    img=Image.new("RGBA",(w,h))
    img.putdata([(255,255,255,round(255*density((x+.5)/w,(y+.5)/h))) for y in range(h) for x in range(w)])
    img.save(path,optimize=True)
