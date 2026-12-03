#!/usr/bin/env python3
"""Stage156 regression: close mismatched water edges across incomplete voxel-page graphs."""
import runpy
from pathlib import Path
n=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage153_fluid_uv.py')))
raw=n['ns']['fixture'](2)
raw[0]=[[0]*16384 for _ in range(3)]
raw[1]=[[0]*8192 for _ in range(3)]
place=n['place'];idx=n['idx']
for z in range(8,18):
    for x in (30,31):place(raw,x,6,z,4,0,slot=1)
    for x in (0,1):place(raw,x,6,z,4,6,slot=2)
records=n['ns']['run'](raw,True,0,True)
bridges=[q for q in records if q[1]==4 and q[2]==idx(31,6,12) and (q[3]&15)==0]
assert len(bridges)==1,bridges
bridge=bridges[0]
assert (bridge[3]&0x01000000)!=0,bridge
assert 0<(bridge[4]>>21)<2047 and 0<(bridge[5]>>21)<2047,bridge
# A same-level water mismatch is not a waterfall: bottom edge must RISE
# into its cell rather than descend below it.
import struct
n['ns']['buffer'](0,n['view'](),0x8A11)
n['ns']['buffer'](2,struct.pack('4I20i',*([0]*8),*([-1]*16)))
mat=[0]*20;mat[16:20]=[0,0,0,8|256]
n['ns']['buffer'](3,struct.pack('20I',*mat))
n['ns']['buffer'](7,struct.pack('8I',*bridge))
n['ns']['buffer'](9,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6)
n['ns']['buffer'](10,bytes(32768));n['ns']['buffer'](24,bytes(24))
program=n['vertex_program']('voxel_misc.vert',b'texCoord')
vertices=n['read_verts'](program,1)[0]
ymin=min(v[1] for v in vertices);ymax=max(v[1] for v in vertices)
assert 6.0<ymin<ymax<=7.0001,(ymin,ymax)
print('Stage156 mismatched GPU neighbour halo: sealed positive-height water wall',ymin,ymax,'PASS')
