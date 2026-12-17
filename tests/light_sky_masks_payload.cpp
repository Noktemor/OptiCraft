#include "world/lighting/Light_Sky_Seed_Masks.h"
#include "world/lighting/Chunk_Light_Grid.h"
#include <cassert>
#include <iostream>
#include <random>

static void test_masks(){
    std::mt19937 rng(7741);size_t tests=0;
    for(size_t nx:{1u,2u,31u,32u,63u,64u,65u,127u,128u,129u})
    for(size_t ny:{1u,3u,7u})for(size_t nz:{1u,2u,9u})for(unsigned mode=0;mode<4;++mode){
        Light_Sky_Seed_Masks masks(nx,ny,nz);
        std::vector<uint8_t> direct(nx*ny*nz),dark(direct.size());
        auto idx=[&](size_t x,size_t y,size_t z){return (y*nz+z)*nx+x;};
        for(size_t y=0;y<ny;++y)for(size_t z=0;z<nz;++z)for(size_t x=0;x<nx;++x){
            bool d=mode==1||(mode>=2&&rng()%3==0),t=mode==0||rng()%3!=0;
            auto i=idx(x,y,z);direct[i]=d;dark[i]=!d&&t;masks.set(x,y,z,d,t);
        }
        const size_t budget=mode==3?1:37;
        while(!masks.done()){auto n=masks.advance(budget);assert(n&&n<=budget);}
        for(size_t y=0;y<ny;++y)for(size_t z=0;z<nz;++z)for(size_t x=0;x<nx;){
            const auto n=unsigned(std::min({nx-x,64-x%64,mode==3?size_t(7):size_t(64)}));
            const uint64_t bits=masks.candidates(x,y,z,n);
            for(unsigned b=0;b<n;++b){
                const auto xx=x+b,i=idx(xx,y,z);
                const bool rim=xx==0||xx+1==nx||z==0||z+1==nz;
                const bool seed=direct[i]&&((xx&&dark[i-1])||(xx+1<nx&&dark[i+1])||(z&&dark[i-nx])||(z+1<nz&&dark[i+nx]));
                assert(masks.interior_seed(xx,y,z)==seed);
                assert(bool((bits>>b)&1)==(seed||(rim&&direct[i])));
            }
            x+=n;
        }
        ++tests;
    }
    std::cout<<"PASS "<<tests<<" sky frontier / scalar oracle cases\n";
}
static void test_payload(){
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    std::mt19937 rng(554);size_t tests=0;
    for(int mode=0;mode<7;++mode){
        Chunk_Light_Grid grid;
        if(mode==0)grid.fill(7);
        if(mode==1||mode==2){std::array<uint32_t,N*N> cutoff{};for(auto& v:cutoff)v=mode==1?H/2:rng()%(H+1);grid.set_initial_direct_sky(cutoff,0);}
        if(mode==3)grid.set_block(0,0,0,15);
        if(mode==4||mode==5)for(int y=0;y<H;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x){grid.set_block(x,y,z,rng()%16);grid.set_sky(x,y,z,rng()%16);}
        if(mode==6){grid.fill(15);grid.set_block(N-1,H-1,N-1,0);}
        std::vector<uint8_t> before(grid.byte_count),after(before.size()),encoded,again;
        grid.unpack(before.data());grid.encode_light_payload(encoded);
        const uint8_t kind=mode==0?0:mode==1?1:mode==2?2:(mode==3||mode==6)?4:3;
        assert(encoded[1]==kind);assert(encoded.size()<=grid.byte_count+3);
        Chunk_Light_Grid restored;restored.fill(9);
        assert(restored.decode_light_payload(encoded));restored.unpack(after.data());assert(after==before);
        restored.encode_light_payload(again);assert(again==encoded);++tests;
        // Every truncation of a small representation; selected truncations of dense.
        for(size_t n=0;n<encoded.size();n+=encoded.size()>2048?4093:1){
            assert(!restored.decode_light_payload(std::span<const uint8_t>(encoded).first(n)));
            restored.unpack(after.data());assert(after==before);++tests;
        }
        for(uint8_t bad:{uint8_t(0),uint8_t(2),uint8_t(255)}){auto copy=encoded;copy[0]=bad;assert(!restored.decode_light_payload(copy));++tests;}
        auto extra=encoded;extra.push_back(0);assert(!restored.decode_light_payload(extra));++tests;
        auto invalid=encoded;invalid[1]=255;assert(!restored.decode_light_payload(invalid));++tests;
        if(kind==2){invalid=encoded;invalid[3]=H+1;assert(!restored.decode_light_payload(invalid));++tests;}
        if(kind==4){invalid=encoded;invalid[4]=invalid[5]=0;assert(!restored.decode_light_payload(invalid));++tests;}
        restored.unpack(after.data());assert(after==before);
        std::cout<<"payload mode "<<mode<<": "<<encoded.size()<<" bytes\n";
    }
    std::cout<<"PASS "<<tests<<" payload roundtrip and rejection cases\n";
}
int main(){test_masks();test_payload();}
