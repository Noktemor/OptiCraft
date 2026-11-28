#!/usr/bin/env python3
"""Run a build/test with a total process-group RSS budget and timeout (Linux)."""
import argparse,os,signal,subprocess,time
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--memory-mib',type=int,default=2048);p.add_argument('--timeout',type=int,default=1800);p.add_argument('command',nargs=argparse.REMAINDER);args=p.parse_args();command=args.command
if command and command[0]=='--':command=command[1:]
child=subprocess.Popen(command,start_new_session=True);peak=0;start=time.monotonic();managed={child.pid}
def stop(signum=None,frame=None):
 for pid in managed:
  try:os.kill(pid,signal.SIGKILL)
  except ProcessLookupError:pass
 try:os.killpg(child.pid,signal.SIGKILL)
 except ProcessLookupError:pass
signal.signal(signal.SIGTERM,stop);signal.signal(signal.SIGINT,stop)
while child.poll() is None:
 states={}
 for entry in Path('/proc').iterdir():
  if not entry.name.isdecimal():continue
  try:
   stat=(entry/'stat').read_text().rsplit(')',1)[1].split()
   states[int(entry.name)]=(int(stat[1]),int(stat[21])*os.sysconf('SC_PAGE_SIZE'))
  except (OSError,ValueError,IndexError):pass
 while True:
  descendants={pid for pid,(parent,_) in states.items() if parent in managed}
  if descendants<=managed:break
  managed|=descendants
 rss=sum(value[1] for pid,value in states.items() if pid in managed)
 peak=max(peak,rss)
 if rss>args.memory_mib*1024**2 or time.monotonic()-start>args.timeout:
  print('Stopped: process-group memory/time budget exceeded',flush=True);stop();break
 time.sleep(.1)
result=child.wait();print(f'Bounded run: peak RSS {peak/1024**2:.1f} MiB, elapsed {time.monotonic()-start:.1f}s, exit {result}',flush=True)
raise SystemExit(result if result>=0 else 128-result)
