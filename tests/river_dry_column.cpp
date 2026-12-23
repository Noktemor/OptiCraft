#include "world/generation/River_Network.h"
#include <chrono>
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <cstdlib>
using Clock=std::chrono::steady_clock;
bool eq(const River_Network::Column& a,const River_Network::Column& b){
    return a.river==b.river&&a.top==b.top&&a.bed==b.bed&&a.water==b.water&&a.fall==b.fall&&a.lake==b.lake;
}
int main(){
    const bool direct=[](){const char* v=std::getenv("OPTICRAFT_RIVER_DIRECT_DRY_COLUMN");return !v||v[0]!='0';}();
    std::vector<double> times;size_t dry=0,wet=0,notBuilt=0;
    uint64_t hash=1469598103934665603ULL;
    for(int style=0;style<3;++style){
        auto height=[=](int x,int z){
            if(style==0)return -30+int(15*std::sin(x*.01)*std::cos(z*.01));
            if(style==1)return 62+int(19*std::sin(x*.007)+13*std::cos(z*.013));
            return 88+int(37*std::sin(x*.017)+25*std::cos(z*.013));
        };
        River_Network net(1234+style,height,63),reference(1234+style,height,63);
        for(auto* n:{&net,&reference}){n->use_fp32_contract(true);n->use_lattice_hydrology(true);}
        for(int i=0;i<64;++i){
            const int x=(i-32)*3*256+(i*43)%256,z=(i%7-3)*3*256+(i*71)%256;
            reference.prewarm_region_at(x,z);
            auto oracle=reference.column_at(x,z);
            auto start=Clock::now();const auto result=net.column_at(x,z);
            const double duration=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
            if(!eq(oracle,result))return 2;
            if(oracle.top<=63){
                ++dry;times.push_back(duration);
                if(!net.region_ready_at(x,z))++notBuilt;
            }else{
                ++wet;if(!net.region_ready_at(x,z))return 3;
            }
            for(int v:{int(result.river),result.top,result.bed,result.water,result.fall,int(result.lake)})hash=(hash^uint32_t(v))*1099511628211ULL;
            // After explicit preparation, the same point remains exact.
            net.prewarm_region_at(x,z);if(!eq(result,net.column_at(x,z)))return 4;
        }
    }
    if(direct?notBuilt!=dry:notBuilt!=0)return 5;
    std::sort(times.begin(),times.end());
    std::cout<<"dry="<<dry<<" wet="<<wet<<" no_region="<<notBuilt<<" hash="<<std::hex<<hash<<std::dec
       <<" dry_p50_us="<<times[times.size()/2]<<" p95="<<times[times.size()*95/100]<<'\n';
}
