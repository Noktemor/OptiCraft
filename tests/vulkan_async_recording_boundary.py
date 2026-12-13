#!/usr/bin/env python3
"""Static contracts for owner-only Vulkan backend, plus exact abandon/getter
bodies exercised with a real std::async recorder (no graphics driver)."""
from pathlib import Path
import sys, zipfile, re, tempfile, subprocess
root=Path(__file__).resolve().parents[1]
z=zipfile.ZipFile(sys.argv[1]) if len(sys.argv)>1 else None
def read(p):return z.read('OptiCraft/'+p).decode() if z else (root/p).read_text()
w=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp')
h=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.h')
def body(s, signature):
    i=s.index('{',s.index(signature));depth=1;j=i+1
    while depth:
        depth+=(s[j]=='{')-(s[j]=='}');j+=1
    return s[i:j]
checks={}
for name in ['start','start_base_certificate','start_base_certificate_async','start_village_batch','start_village_overlay_preview','poll_village_batch','poll_village_overlay_preview','start_overlay_certified','start_overlay_impl','poll','poll_overlay_snapshot','audit_generated_chunk']:
    checks[name+' checks recorder ownership']='recordingPending()' in body(w,'VulkanMaterialWorldgen::'+name+'(')
for name in ['village_batch_busy','village_overlay_preview_busy','village_tiles','village_execution_ready','village_batch_output','overlaySnapshotAvailable','base_ticket','overlay_reference']:
    checks[name+' checks recorder ownership']='recordingPending()' in body(h,name+'(')
a=body(w,'VulkanMaterialWorldgen::abandon(')
checks['abandon disables before checking ownership']='disabled_=true;' in a and 'if(recordingPending())return;' in a and a.index('disabled_=true;')<a.index('if(recordingPending())return;')<a.index('count_=0;')
checks['abandon does not wait']='.wait(' not in a and '.get(' not in a
checks['async worker bypasses owner-only guard']='return start_impl(*gen' in body(w,'VulkanMaterialWorldgen::start_base_certificate_async(')
checks['destructor still joins before retirement']='baseRecording_.wait()' in body(w,'VulkanMaterialWorldgen::~VulkanMaterialWorldgen(') and body(w,'VulkanMaterialWorldgen::~VulkanMaterialWorldgen(').index('baseRecording_.wait()')<body(w,'VulkanMaterialWorldgen::~VulkanMaterialWorldgen(').index('retireSubmission()')
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'Static {sum(checks.values())}/{len(checks)}',flush=True)
# Extract exact original member bodies; exercise owner/recorder handoff with
# synthetic data. Do not simulate Vulkan calls or claim hardware coverage.
getter=body(h,'base_ticket(')
source='''#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
struct Harness {
 std::future<bool> baseRecording_; std::atomic<bool> disabled_{false};
 size_t count_=1; uint64_t baseTicket_=123; int lastOverlayReference_=1; std::array<int,9> certifiedLevels_{};
 bool recordingPending() const noexcept {return baseRecording_.valid();}
 uint64_t base_ticket() const noexcept GETTER
 void abandon() noexcept ABANDON
};
int main(){int passed=0,total=0;auto check=[&](bool x,const char* name){++total;passed+=x;std::cout<<(x?"PASS ":"FAIL ")<<name<<'\\n';};
 Harness h;check(h.base_ticket()==123,"idle ticket available");
 std::promise<void> entered,release;auto go=release.get_future().share();
 h.baseRecording_=std::async(std::launch::async,[&]{entered.set_value();go.wait();h.baseTicket_=456;h.count_=9;return true;});entered.get_future().wait();
 check(h.base_ticket()==0,"busy ticket hidden");
 // Watchdog unblocks the recorder even for the old blocking abandon.
 std::thread watchdog([&]{std::this_thread::sleep_for(300ms);release.set_value();});
 auto start=std::chrono::steady_clock::now();h.abandon();auto elapsed=std::chrono::steady_clock::now()-start;
 std::cout<<"abandon duration (us): "<<std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()<<'\\n';
 check(elapsed<150ms,"abandon returns without waiting for recorder");check(h.disabled_,"publication revoked");
 watchdog.join();h.baseRecording_.get();check(h.base_ticket()==0,"completed abandoned recorder cannot publish ticket");
 check(h.count_==9,"abandon did not modify worker state before handoff");
 std::cout<<passed<<'/'<<total<<" runtime checks\\n";return passed!=total;}
'''.replace('GETTER',getter).replace('ABANDON',a)
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'test.cpp').write_text(source)
    subprocess.run(['g++','-std=c++20','-pthread',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    r=subprocess.run([str(p/'test')],timeout=3)
raise SystemExit(r.returncode!=0 or not all(checks.values()))
