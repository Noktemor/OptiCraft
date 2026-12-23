#include "world/generation/River_Network.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>
#include <string_view>

namespace {
using Column=River_Network::Column;
bool same(const Column&a,const Column&b){
    return a.river==b.river&&a.top==b.top&&a.water==b.water&&a.bed==b.bed&&a.fall==b.fall&&a.lake==b.lake;
}
int terrain(int style,int x,int z){
    if(style==0)return 48+int(12*std::sin(x*.01)*std::cos(z*.01));
    if(style==1)return 88+int(27*std::sin(x*.017)+22*std::cos(z*.013)+13*std::sin((x+z)*.025));
    if(style==2){
        const int xx=int(uint32_t(x)&255),zz=int(uint32_t(z)&255);
        return 67+std::min({xx,255-xx,zz,255-zz})/3+int(7*std::sin(x*.018+z*.024));
    }
    return 84+int(35*std::sin(x*.011)*std::cos(z*.008)+10*std::sin((x-z)*.04));
}
}
int main(int argc,char** argv){
    const bool compact=argc>1&&std::string_view(argv[1])=="compact";
    using Clock=std::chrono::steady_clock;
    uint64_t hash=1469598103934665603ULL,water=0,lakes=0,falls=0,points=0,cells=0;
    auto mix=[&](uint32_t v){for(int i=0;i<4;++i)hash=(hash^uint8_t(v>>(8*i)))*1099511628211ULL;};
    std::vector<double> first,tile;
    for(int style=0;style<4;++style){
        River_Network net(31337+style,[=](int x,int z){return terrain(style,x,z);},63);
        net.use_fp32_contract(true);net.use_lattice_hydrology(true);net.use_compact_watershed(compact);
        for(auto site:{std::array{0,0},std::array{-1,-1},std::array{3,-4},std::array{-33,24}}){
            const int rx=site[0],rz=site[1],wx=rx*256,wz=rz*256;
            const auto a=Clock::now();net.prewarm_region_at(wx,wz);const auto b=Clock::now();
            first.push_back(std::chrono::duration<double,std::milli>(b-a).count());
            std::vector<std::pair<std::array<int,2>,Column>> ready;
            for(int z=0;z<256;z+=11)for(int x=0;x<256;x+=7){
                const auto col=net.try_column_at(wx+x,wz+z);assert(col);
                ready.push_back({{x,z},*col});++points;
            }
            std::vector<Column> all(256*256);
            for(int tz=0;tz<8;++tz)for(int tx=0;tx<8;++tx){
                std::array<Column,1024> out{};
                const auto start=Clock::now();net.copy_chunk_columns(rx*8+tx,rz*8+tz,out);
                tile.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
                for(int z=0;z<32;++z)for(int x=0;x<32;++x)
                    all[(tz*32+z)*256+tx*32+x]=out[z*32+x];
            }
            for(auto& [pos,col]:ready)assert(same(col,all[pos[1]*256+pos[0]]));
            for(const auto& c:all){mix(c.river);mix(c.top);mix(c.water);mix(c.bed);mix(c.fall);mix(c.lake);water+=c.river;lakes+=c.lake;falls+=c.fall!=INT32_MIN;++cells;}
            // A point in an evicted tile is still exact, whether or not the
            // tile is rebuilt. Use region boundaries and negative coordinates.
            for(int z:{0,31,32,127,128,254,255})for(int x:{0,31,32,127,128,254,255}){
                assert(same(net.column_at(wx+x,wz+z),all[z*256+x]));
                auto ready=net.try_column_at(wx+x,wz+z);
                assert(ready&&same(*ready,all[z*256+x]));
            }
        }
    }
    assert(cells==1048576);
    if(compact)assert(hash==0xecb436a1de66e493ULL && water==34150 && lakes==7377 && falls==3414);
    else assert(hash==0x29f8a9877a3983cdULL && water==39642 && lakes==11177 && falls==4008);
    std::sort(first.begin(),first.end());std::sort(tile.begin(),tile.end());
    std::cout<<"RIVER_HASH "<<std::hex<<hash<<std::dec<<" cells="<<cells<<" water="<<water<<" lakes="<<lakes<<" falls="<<falls<<" ready_points="<<points<<" region_p50_ms="<<first[first.size()/2]<<" region_p95_ms="<<first[first.size()*95/100]<<" tile_p50_us="<<tile[tile.size()/2]<<" tile_p95_us="<<tile[tile.size()*95/100]<<'\n';
}
