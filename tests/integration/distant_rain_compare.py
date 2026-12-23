"""Shader parity and software checks for the world-space rain volume."""
from math import cos, dist, floor
from pathlib import Path
import re

root = Path(__file__).resolve().parents[2]
copies = [
    "assets/shaders/sky_object_fragment.glsl",
    "assets/shaders/terrain_gpu_fragment.glsl",
    "assets/shaders/terrain_gpu_misc_fragment.glsl",
    "assets/vulkan_shaders/sky.frag",
    "assets/vulkan_shaders/dynamic_light.glsl",
]
def shared(p):
    s = (root / p).read_text()
    return re.search(r"// DISTANT_RAIN_BEGIN.*?// DISTANT_RAIN_END", s, re.S).group()
assert len({shared(p) for p in copies}) == 1
profile = shared(copies[0])
assert "cloudiness<=.31 || reach<=44.0 || sun.y<=.02" in profile
assert "d-10.0,d+14.0,reach" in profile
assert "texture(" not in profile

def smooth(a,b,x):
    u = min(1.,max(0.,(x-a)/(b-a)))
    return u*u*(3.-2.*u)

def frac(x):
    return x-floor(x)

# Evaluate the geometric profile independently of framebuffer motion.
def density(x,y,z,t=0.):
    u = (x+70.+t*.31-(y-80.)*.105)/156.
    v = (z+18.-t*.12+(y-80.)*.055)/156.
    i,j = floor(u),floor(v)
    q = (frac(u)-(.43+.14*frac(i*.75488+j*.56984)))/.28
    r = (frac(v)-(.43+.14*frac(i*.43858+j*.91439)))/.34
    return (1-smooth(.10,1.,q*q+r*r))*(1-smooth(127.,174.,y))*(.84+.16*cos(q*7.+r*2.1))

def opacity(eye,target,cloudiness=.62):
    reach = dist(eye,target)
    delta = [(b-a)/reach for a,b in zip(eye,target)]
    wet = sum(smooth(d-10.,d+14.,reach)*density(*(a+k*d for a,k in zip(eye,delta)))
              for d in (54.,80.,106.,132.))
    return smooth(.31,.70,cloudiness)*(1.-2.**(-.94*wet))

lookout=(.5,101.7,26.5)
moved=(10.5,101.7,26.5)
target=(0.,70.,-82.)
assert opacity(lookout,target) > .25
assert abs(opacity(lookout,target)-opacity(moved,target)) < .03
assert opacity(lookout,(-60.,70.,-82.)) == 0.
assert opacity(lookout,(.5,101.7,1.5)) == opacity(lookout,target,.18) == 0.
assert any(density(x,80.,-100.)>0 for x in range(-30,40))
assert density(-70.001,80.,-100.) == density(-69.999,80.,-100.) == 0.
print("PASS all five GLSL copies agree; the cloud-only shower stays fixed under a camera step, with dry near, clear, adjacent and lattice-edge controls.")
