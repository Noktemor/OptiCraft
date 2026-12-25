#!/usr/bin/env python3
"""Compare the 26.4.1 tick-function reference without conflating piston block events and input edits."""
import sys
from analyze import labels, points, parse

PISTON_PHASE = frozenset(i for i,(name,_,_,_) in enumerate(points) if name in ("bud","piston"))
PAYLOAD_POINTS = frozenset(i for i,(name,_,_,_) in enumerate(points) if name in ("sticky1","sticky2"))

def details(path, reference=False):
    raw=parse(path)
    before=[[0]*64 for _ in points]
    payload={}
    frames=-1
    seen_before=set()
    for line in open(path,encoding="utf8",errors="replace"):
        if "OCFRAME " in line:
            frames=int(line.split()[-1])
        if "MISSING " in line:
            raise ValueError(f"missing reference block in {path}: {line}")
        if "BEFORE " in line:
            i=int(line.split()[-1])
            if not reference or i not in PISTON_PHASE or not 0<=frames<64 or (i,frames) in seen_before:
                raise ValueError(f"unexpected BEFORE record: {line}")
            seen_before.add((i,frames))
            before[i][frames]=1
        if "PAYLOAD " in line:
            i,t,d,value=map(int,line.split()[-4:])
            key=i,t,d
            if i not in PAYLOAD_POINTS or t not in (14,30,46,62) or d not in (1,2) or key in payload or value not in (0,1):
                raise ValueError(f"invalid/missing piston payload: {line}")
            payload[key]=value
    if reference and any(not 0<sum(before[i])<64 for i in PISTON_PHASE):
        raise ValueError(f"missing or nonvarying BEFORE channel in {path}")
    expected_payload={(i,t,d) for i in PAYLOAD_POINTS for t in (14,30,46,62) for d in (1,2)}
    if payload.keys()!=expected_payload:
        raise ValueError(f"incomplete payload in {path}: {len(payload)}/{len(expected_payload)}")
    return raw,before,payload

def main():
    java,repeat,opti=map(str,sys.argv[1:4])
    a,before,p=details(java,True)
    # The earlier Java run has only OCVAL, not the subsequently added BEFORE
    # and PAYLOAD probes. Repeatability is demonstrated for the shared channels.
    assert a==parse(repeat),"historical Java OCVAL channels are not repeatable"
    b,_,q=details(opti)
    raw=sum(x!=y for aa,bb in zip(a,b) for x,y in zip(aa,bb))
    corrected=[before[i] if i in PISTON_PHASE else x for i,x in enumerate(a)]
    count=len(points)*64
    bad=[(i,t,corrected[i][t],b[i][t]) for i in range(len(points)) for t in range(64) if corrected[i][t]!=b[i][t]]
    for i,t,j,o in bad[:40]:
        print("MISMATCH",points[i],t,"Java",j,"Opti",o)
    print(f"Historical Java OCVAL repeat: PASS; raw OCVAL mismatches {raw}")
    print(f"Same-phase {count-len(bad)}/{count}, payload {sum(p[k]==q[k] for k in p)}/{len(p)}")
    print(f"BEFORE channels {len(PISTON_PHASE)} (explicit next tick pre-input observation, no global shift)")
    if bad or p!=q:return 1
    return 0

if __name__=="__main__":
    if len(sys.argv)!=4:raise SystemExit("usage: compare_phase.py repeat.log real2.log opti.log")
    raise SystemExit(main())
