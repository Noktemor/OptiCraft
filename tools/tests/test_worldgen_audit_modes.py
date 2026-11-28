#!/usr/bin/env python3
"""CPU replay is compiled only in audit builds; normal builds trust GPU words."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
source=r'''
#include "world/generation/Gpu_Overlay_Work.h"
#include <stdexcept>
int main(){
 std::vector<uint32_t> base(Gpu_Overlay_Work::block_words),ops{1u};Gpu_Overlay_Work work;
 if(!work.prepare(0,base,ops))throw std::runtime_error("Work preparation");
 std::vector<uint32_t> result(Gpu_Overlay_Work::block_words+Gpu_Overlay_Work::meta_words+work.packet.tasks.size());
 result[0]=1;result.back()=1;uint64_t edits=0;
 if(!work.verify(result,edits)||edits!=1)throw std::runtime_error("Valid result rejected");
 result[0]=2;
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
 if(work.verify(result,edits))throw std::runtime_error("Audit accepted mismatched GPU words");
#else
 if(!work.verify(result,edits))throw std::runtime_error("Normal build replayed CPU reference");
#endif
}
'''
with tempfile.TemporaryDirectory() as directory:
 p=Path(directory);(p/'test.cpp').write_text(source)
 for audit in [False,True]:
  command=['c++','-std=c++20','-O2','-I'+str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')]
  if audit:command.append('-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1')
  subprocess.run(command,check=True);subprocess.run([str(p/'test')],check=True)
print('Audit mode rejects mismatches; normal mode accepts GPU output without CPU replay: PASS')
