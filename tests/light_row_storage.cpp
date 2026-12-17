#include "world/chunks/Chunk.h"
#include "world/lighting/Light_DOD_Kernels.h"
#include <array>
#include <random>
#include <iostream>
#include <cstdlib>
int main(){
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    static_assert(N==32&&H==32);
    size_t cases=0;
    auto check=[&](bool ok){if(!ok){std::cerr<<"FAIL row storage case "<<cases<<'\n';std::exit(1);}++cases;};
    std::mt19937 rng(11238);
    std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat{};
    for(unsigned palette:{1u,2u,3u,9u,32u,257u})for(int pattern=0;pattern<3;++pattern){
        for(size_t i=0;i<flat.size();++i)flat[i]=Block_ID((pattern==0?i/64:pattern==1?i/1024:rng())%palette);
        Chunk_Block_Grid g;g.assign_flat(flat.data());
        for(int compressed=0;compressed<2;++compressed){
            if(compressed)g.compress_readmostly();
            std::array<Block_ID,N> ids{};bool equal=true;
            for(int y=0;y<H;++y)for(int z=0;z<N;++z){
                g.unpack_row(y,z,ids.data());
                equal&=std::equal(ids.begin(),ids.end(),flat.begin()+(y*N+z)*N);
            }
            check(equal);
        }
    }
    for(int mode=0;mode<5;++mode){
        Chunk_Light_Grid g;
        if(mode==1)g.fill(7);
        if(mode==2||mode==3){std::array<uint32_t,N*N> cutoff{};for(auto& v:cutoff)v=mode==2?H/2:rng()%(H+1);g.set_initial_direct_sky(cutoff,0);}
        if(mode==4)for(int y=0;y<H;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x){g.set_block(x,y,z,rng()%16);g.set_sky(x,y,z,rng()%16);}
        std::array<uint8_t,N> row{};bool equal=true;
        for(int y=0;y<H;++y)for(int z=0;z<N;++z){g.read_block_row(y,z,row.data());for(int x=0;x<N;++x)equal&=row[x]==g.get_block(x,y,z);}
        check(equal);
        const int constant=g.constant_block_level();
        if(constant>=0){bool valid=true;for(int y=0;y<H;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x)valid&=constant==g.get_block(x,y,z);check(valid);}
    }
    std::array<uint8_t,N> a,b,ta,tb,ab,ba;
    for(unsigned i=0;i<256;++i){
        for(int x=0;x<N;++x){a[x]=i/16;b[x]=i%16;ta[x]=x&1;tb[x]=(x>>1)&1;}
        Light_DOD::face_candidates(ab.data(),ba.data(),a.data(),b.data(),ta.data(),tb.data(),N);
        bool valid=true;for(int x=0;x<N;++x){valid&=bool(ab[x])==(tb[x]&&a[x]>int(b[x])+1);valid&=bool(ba[x])==(ta[x]&&b[x]>int(a[x])+1);}check(valid);
        Light_DOD::block_row_candidates(ab.data(),a.data(),ta.data(),uint8_t(i%16),N);
        valid=true;for(int x=0;x<N;++x)valid&=bool(ab[x])==(ta[x]&&a[x]<i%16);check(valid);
    }
    std::cout<<"RESULT "<<cases<<'/'<<cases<<" row storage and SIMD cases\n";
}
