#!/usr/bin/env python3
import argparse, pathlib, subprocess, tempfile
p=argparse.ArgumentParser();p.add_argument('--baseline',type=pathlib.Path);p.add_argument('--sanitize',action='store_true');p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=pathlib.Path(__file__).resolve().parents[1]
s=(a.baseline/'Village_System.cpp' if a.baseline else r/'src/mobs/village/Village_System.cpp').read_text()
trader=s[s.index('const Village_System::Resident* Village_System::trader()'):s.index('bool Village_System::interact(')]
trade=s[s.index('bool Village_System::trade('):s.index('std::string Village_System::serialize()')]
with tempfile.TemporaryDirectory() as d:
 t=pathlib.Path(d);(t/'trade_route.inc').write_text(trader+trade)
 flags=['-std=c++20','-O2','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(r/'src'),'-I'+a.glm_include,'-I'+d]
 if a.baseline:flags+=['-DBASELINE']
 if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie']
 out=t/'test';subprocess.run(['g++',*flags,str(r/'tests/trade_transaction.cpp'),str(a.baseline/'Inventory.cpp' if a.baseline else r/'src/entities/player/Inventory.cpp'),'-o',str(out)],check=True);raise SystemExit(subprocess.run([str(out)]).returncode)
