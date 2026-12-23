#include "world/generation/Ridge_Height_Prefetch.h"
#include <cassert>
#include <iostream>
using namespace Worldgen_Ridge;
int main(){
 Height_Prefetch box(7,{},-256,511);assert(!box.offerRegion(0,0));box.attach();
 assert(box.offerRegion(0,0));assert(!box.offerRegion(0,0));
 auto request=box.takeGpu();assert(request&&request->worldEpoch==7&&!box.takeGpu());
 Height_Result r{*request,std::vector<int32_t>(193*193,67)};
 auto forged=r;forged.request.worldEpoch=8;assert(box.submitGpu(forged));assert(!box.takeVerify());
 assert(box.submitGpu(r));std::array<double,64> row{};
 assert(!box.copyRow(-256,-256,4,row)); // unverified candidate cannot escape
 auto verify=box.takeVerify();assert(verify);box.finishVerify(std::move(*verify),false);
 assert(!box.copyRow(-256,-256,4,row));
 assert(box.offerRegion(0,0));request=box.takeGpu();assert(request);
 r={*request,std::vector<int32_t>(193*193,42)};assert(box.submitGpu(r));
 verify=box.takeVerify();assert(verify);box.finishVerify(std::move(*verify),true);
 assert(box.copyRow(-256,-256,4,row)&&row.front()==42&&row.back()==42);
 assert(!box.copyRow(-255,-256,4,row)&&!box.copyRow(500,-256,4,row));
 assert(!box.offerRegion(0,0));
 for(int x=1;x<=4;++x)assert(box.offerRegion(x,0));assert(!box.offerRegion(5,0));
 box.detach();assert(!box.takeGpu()&&!box.offerRegion(5,0));assert(box.copyRow(-256,-256,4,row));
 const auto st=box.stats();assert(st.verified==1&&st.rejected==2&&st.rows==2);
 std::cout<<"PASS bounded mailbox, stale epoch rejection, unverified exclusion, CPU verified reuse, detach\n";
}
