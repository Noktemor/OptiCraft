#include "world/generation/River_Network.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>
using Clock=std::chrono::steady_clock;
bool eq(const River_Network::Column&a,const River_Network::Column&b){return a.river==b.river&&a.top==b.top&&a.water==b.water&&a.bed==b.bed&&a.fall==b.fall&&a.lake==b.lake;}
int main(){
    std::vector<double> sparse,dense;uint64_t hash=1469598103934665603ULL;size_t count=0;
    for(int style=0;style<3;++style){
        auto height=[=](int x,int z){return 83+int(28*std::sin(x*.013+style)+26*std::cos(z*.011)+12*std::sin((x+z)*.021));};
        River_Network n(31337+style,height,63),oracle(31337+style,height,63);
        for(auto* v:{&n,&oracle}){v->use_fp32_contract(true);v->use_lattice_hydrology(true);}
        for(int i=0;i<12;++i){
            int rx=i*3-17,rz=i%5*3-5;int wx=rx*256,wz=rz*256;
            n.prewarm_region_at(wx,wz);oracle.prewarm_region_at(wx,wz);
            auto run=[&](int x,int z,std::vector<double>& times){
                auto start=Clock::now();auto got=n.column_at(wx+x,wz+z);
                times.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
                auto ref=oracle.try_column_at(wx+x,wz+z);if(!ref||!eq(got,*ref))return false;
                for(int val:{int(got.river),got.top,got.water,got.bed,got.fall,int(got.lake)})hash=(hash^uint32_t(val))*1099511628211ULL;
                ++count;return true;
            };
            // Single cold point per tile across all 64 cells.
            for(int z=0;z<8;++z)for(int x=0;x<8;++x)
                if(!run(x*32+17,z*32+9,sparse))return 2;
            // Dense sequence repeats one tile, forcing promotion when useful.
            for(int z=64;z<96;++z)for(int x=64;x<96;++x)
                if(!run(x,z,dense))return 3;
        }
    }
    if(count!=39168||hash!=0xfa9df23de9635fcfULL)return 4;
    auto stat=[](auto v){std::sort(v.begin(),v.end());return std::array<double,2>{v[v.size()/2],v[v.size()*95/100]};};
    const auto s=stat(sparse),d=stat(dense);
    std::cout<<"points="<<count<<" hash="<<std::hex<<hash<<std::dec<<" sparse_p50_us="<<s[0]<<" sparse_p95_us="<<s[1]<<" dense_p50_us="<<d[0]<<" dense_p95_us="<<d[1]<<'\n';
}
