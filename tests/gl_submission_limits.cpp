#include "rendering/GL_Submission_Limits.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <vector>
using namespace GL_Submission_Limits;
int main() {
    int passed=0,total=0;
    auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    check(batch_capacity(512,65535)==113,"minimum GL group count limits 512-slot allocation to 113 chunks");
    check(batch_capacity(512,65535)*576<=65535,"greedy dispatch legal");
    check(batch_capacity(512,65535)*16<=65535,"misc dispatch legal");
    check(batch_capacity(512,65535)*154<=65535,"volume dispatch legal");
    check(batch_capacity(512,1000000)==512,"storage bound wins on large group limit");
    check(batch_capacity(512,575)==0,"too few groups rejected");
    check(batch_capacity(512,576)==1,"exact one chunk");
    check(batch_capacity(0,65535)==0,"no allocation capacity");
    check(remaining_budget(4,0)==4,"empty budget");
    check(remaining_budget(4,4)==0,"exhausted budget");
    check(remaining_budget(4,8)==0,"oversized first payload cannot underflow budget");
    check(can_submit(0,2,8)&&can_submit(1,2,8)&&!can_submit(2,2,8),"normal/urgent shared in-flight cap");
    check(!can_submit(8,99,8)&&!can_submit(9,99,8),"ring cap independent of policy");
    check(!can_submit(0,0,8),"zero policy cap");
    check(!wait_made_progress(8,8)&&!wait_made_progress(1,1),"timeout and map failure abort synchronous drain");
    check(wait_made_progress(8,7)&&wait_made_progress(8,0),"actual completion permits further submissions");
    bool all=true; size_t at=0, batches=0; const auto cap=batch_capacity(512,65535);
    for(;at<4097;at+=cap){auto n=std::min(cap,4097-at); all &= n*576<=65535 && n<=512;++batches;}
    check(all&&batches==37,"4097 chunk capture split into legal dispatches");
    // Exhaustive limits and simulated normal in-flight decisions, not a GL driver test.
    bool limits=true; for(size_t groups=0;groups<1000000;groups+=17){auto n=batch_capacity(512,groups);limits&=n<=512&&n*576<=groups&&(n==512||(n+1)*576>groups);}
    check(limits,"58824 workgroup-limit cases");
    std::cout<<passed<<'/'<<total<<" checks passed\n";return passed==total?0:1;
}
