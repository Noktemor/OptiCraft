#!/usr/bin/env python3
"""Compile the actual manager drain against the isolated owner harness."""
import argparse, os, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');a=p.parse_args()
r=Path(__file__).resolve().parents[1];s=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
i=s.index('void Chunk_Manager::drain_gpu_generation_stop(bool closing)');j=s.index('{',i)+1;depth=1
while depth:
    depth+=(s[j]=='{')-(s[j]=='}');j+=1
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'gpu_producer_attach_body.inc').write_text(s[i:j]+'\n')
    cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-g','-pthread','-I'+str(r/'src'),'-I'+str(d)]
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run(cmd+[str(r/'tests/gpu_producer_attach.cpp'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test')],check=True)
