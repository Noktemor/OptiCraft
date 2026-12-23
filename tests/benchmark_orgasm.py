"""Measure production planning with deterministic substitutes. Optionally pass a 219 tree."""
import os, subprocess, sys, tempfile
from pathlib import Path

main=r"""
#include <chrono>
int main(){
    using Clock=std::chrono::steady_clock;
    Chunk_Manager a;
    a.m_player_chunk_y=4;
    a.m_vertical_half=12;
    a.m_load_radius=40;
    a.m_gpu_generation_cpu_radius=6;
    a.m_vulkan_primary=true;
    a.m_requested_chunks.keys.emplace(100,0,0); // hold CPU admissions at capacity
    std::vector<double> times;
    uint64_t hash=0;
    for(int i=0;i<105;++i){
        a.m_player_chunk={i,-7};
        auto start=Clock::now();
        a.pump();
        auto& q=a.m_gpu_visual_backlog;
        assert(q.size()==158400);
        size_t fast=0;
        for(int j=0;j<128;++j){
            bool fair=(j%4==3);
            auto& index=fair?a.m_gpu_visual_fair_cursor:fast;
            index%=q.size();
            auto p=READ_POSITION;
            ++index;
            hash=hash*131+uint64_t(p.x*997+p.y*53+p.z);
        }
        auto stop=Clock::now();
        if(i>=5)times.push_back(std::chrono::duration<double,std::micro>(stop-start).count());
    }
    std::sort(times.begin(),times.end());
    std::cout<<"median_us="<<(times[49]+times[50])/2<<" p95_us="<<times[94]<<" hash="<<hash<<"\n";
}
"""
def run(root):
    route=root/'tests/chunk_residency_route.py'
    ns={'__file__':str(route)}
    exec(route.read_text().split('with tempfile.TemporaryDirectory()')[0],ns)
    cpp=ns['code'].split('int main(){')[0]
    read='q.at(index,fair)' if 'GpuPlan<' in cpp else 'q[index]'
    with tempfile.TemporaryDirectory() as d:
        exe=Path(d)/'bench'
        src=exe.with_suffix('.cpp')
        src.write_text(cpp+main.replace('READ_POSITION',read))
        subprocess.run([os.getenv('CXX','g++'),'-O2','-std=c++20','-I',root/'src',src,'-o',exe],check=True)
        result=subprocess.check_output([exe],text=True).strip()
        print(root,result,flush=True)
        return result.split('hash=')[1]
if __name__=='__main__':
    hashes=[run(Path(p).resolve()) for p in sys.argv[1:]]
    current=run(Path(__file__).resolve().parents[1])
    assert all(h==current for h in hashes)
