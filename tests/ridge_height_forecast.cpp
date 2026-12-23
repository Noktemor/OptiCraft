#include "world/generation/Ridge_Height_Prefetch.h"
#include <cassert>
#include <iostream>
using namespace Worldgen_Ridge;
int main(){
 Height_Prefetch b(1,{},-256,511);b.attach();
 const std::array<Height_Prefetch::Region,4> east{{{0,0},{1,0},{2,0},{3,0}}};
 assert(b.replaceForecast(east));auto a=b.takeGpu();assert(a&&a->x==-256);
 const std::array<Height_Prefetch::Region,3> west{{{-1,0},{-2,0},{-3,0}}};
 assert(b.replaceForecast(west));assert(!b.takeGpu()); // old active must survive
 Height_Result obsolete{*a,std::vector<int32_t>(193*193,42)};assert(b.submitGpu(obsolete));assert(!b.takeVerify());
 a=b.takeGpu();assert(a&&a->x==-512);
 Height_Result ok{*a,std::vector<int32_t>(193*193,43)};assert(b.submitGpu(ok));
 auto v=b.takeVerify();assert(v);
 assert(b.replaceForecast(east));b.finishVerify(std::move(*v),true);
 assert(b.stats().verified==0&&b.stats().canceled==7);
 auto r=b.takeGpu();assert(r&&r->x==-256);assert(b.submitGpu(obsolete)); // stale doesn't clear r
 assert(!b.takeGpu());ok={*r,std::vector<int32_t>(193*193,44)};assert(b.submitGpu(ok));v=b.takeVerify();assert(v);
 b.finishVerify(std::move(*v),true);assert(b.stats().verified==1);
 const auto before=b.stats().offered;assert(b.replaceForecast(east));assert(b.stats().offered==before);
 const std::array<Height_Prefetch::Region,2> reverse{{{3,0},{2,0}}};
 assert(b.replaceForecast(reverse));r=b.takeGpu();assert(r&&r->x==512);
 Height_Prefetch q(2,{},-256,511);q.attach();
 std::array<Height_Prefetch::Region,12> many{};for(int i=0;i<12;++i)many[i]={i,4};
 assert(q.replaceForecast(many));assert(q.stats().offered==4);
 const std::array<Height_Prefetch::Region,4> ordered{{{3,4},{1,4},{2,4},{0,4}}};
 assert(q.replaceForecast(ordered));assert(q.stats().offered==4&&q.stats().canceled==0);
 auto first=q.takeGpu();assert(first&&first->requestId==4&&first->x==512);
 assert(q.replaceForecast({}));assert(!q.takeGpu());
 Height_Result rr{*first,std::vector<int32_t>(193*193,77)};assert(q.submitGpu(rr)&&!q.takeVerify());
 assert(q.stats().canceled==4);q.detach();assert(!q.replaceForecast(ordered));
 Height_Prefetch compact(3,{},-256,511,32);compact.attach();
 const std::array<Height_Prefetch::Region,2> compactRegions{{{-2,3},{0,-1}}};
 assert(compact.replaceForecast(compactRegions));auto ct=compact.takeGpu();
 assert(ct&&ct->x==-544&&ct->z==736&&ct->width==81&&ct->height==81);
 Height_Result compactResult{*ct,std::vector<int32_t>(81*81)};
 for(size_t i=0;i<compactResult.heights.size();++i)compactResult.heights[i]=int32_t(i);
 assert(compact.submitGpu(compactResult));auto cv=compact.takeVerify();assert(cv);
 compact.finishVerify(std::move(*cv),true);
 std::array<int32_t,81*81> data{};assert(compact.copyRect(ct->x,ct->z,4,81,81,data));
 assert(data.front()==0&&data.back()==81*81-1);
 assert(!compact.copyRect(ct->x-4,ct->z,4,81,81,data));
 assert(compact.stats().rows==81);
 auto nextCompact=compact.takeGpu();assert(nextCompact&&nextCompact->x==-32&&nextCompact->z==-288);
 std::cout<<"forecast active identity, stale result, validation cancel, stable IDs, reordered pending PASS\n";
}
