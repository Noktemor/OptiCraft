#!/usr/bin/env python3
"""Compile actual recovery body against an isolated harness (not a GPU test)."""
import argparse, os, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--include',action='append',default=[]);p.add_argument('--sanitize',action='store_true');a=p.parse_args()
r=Path(__file__).resolve().parents[1];s=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
i=s.index('size_t Chunk_Manager::recover_detached_gpu_claims()');j=s.index('{',i)+1;depth=1
while depth:
 depth+=(s[j]=='{')-(s[j]=='}');j+=1
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'gpu_device_loss_recovery_body.inc').write_text(s[i:j]+'\n')
 cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-g','-pthread','-I'+str(r/'src'),'-I'+str(d),*['-I'+x for x in a.include]]
 if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
 subprocess.run(cmd+[str(r/'tests/gpu_device_loss_recovery.cpp'),'-o',str(d/'test')],check=True)
 subprocess.run([str(d/'test')],check=True)
