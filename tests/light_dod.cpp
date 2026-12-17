#include "world/lighting/Light_Block_Wave.h"
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#include "world/lighting/Light_Optical_Mask.h"
#include "world/lighting/Chunk_Light_Grid.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <queue>
#include <random>
#include <tuple>

// Independent scalar oracle: strongest source first; no bitplanes or padding.
static std::vector<uint8_t> oracle(size_t nx,size_t ny,size_t nz,const std::vector<uint8_t>& transparent,std::vector<uint8_t> values,bool sky=false){
    using Entry=std::pair<uint8_t,size_t>;
    std::priority_queue<Entry> queue;
    for(size_t i=0;i<values.size();++i)if(values[i])queue.emplace(values[i],i);
    while(!queue.empty()){
        auto [v,i]=queue.top();queue.pop();
        if(v!=values[i]||v<=1)continue;
        const size_t x=i%nx,z=i/nx%nz,y=i/(nx*nz);
        auto visit=[&](size_t j,bool down=false){const uint8_t next=sky&&down&&v==15?15:uint8_t(v-1);
            if(transparent[j]&&values[j]<next){values[j]=next;queue.emplace(next,j);}};
        if(x)visit(i-1);if(x+1<nx)visit(i+1);
        if(z)visit(i-nx);if(z+1<nz)visit(i+nx);
        if(y)visit(i-nx*nz,true);if(y+1<ny)visit(i+nx*nz);
    }
    return values;
}
static void wave_tests(){
    std::mt19937 rng(55421);
    size_t cases=0;
    for(size_t nx:{1u,2u,31u,32u,63u,64u,65u,127u,128u,129u})
        for(size_t ny:{1u,3u,9u})for(size_t nz:{1u,4u,11u})for(int mode=0;mode<4;++mode){
            const size_t n=nx*ny*nz;Light_Block_Wave wave(nx,ny,nz);
            std::vector<uint8_t> t(n),sources(n),actual(n);
            Light_Optical_Mask mask(n);
            for(size_t i=0;i<n;++i){
                t[i]=mode==1||rng()%5!=0;
                if(mode&1)mask.set(i,t[i]);
                else if(t[i])wave.transparent(i%nx,i/(nx*nz),i/nx%nz);
                if(mode!=0&&(rng()%(mode==2?3:37)==0||i==nx-1||i==nx/2)){
                    const uint8_t a=uint8_t(rng()%16),b=uint8_t(rng()%16);
                    sources[i]=std::max(a,b);wave.seed_index(i,a);wave.seed_index(i,b);
                }
            }
            if(mode&1)for(size_t y=0;y<ny;++y)for(size_t z=0;z<nz;++z)for(size_t x=0;x<nx;x+=64){
                const unsigned count=unsigned(std::min(size_t(64),nx-x));
                wave.set_transparent_word(x,y,z,mask.transparent_word((y*nz+z)*nx+x,count));
            }
            size_t calls=0;
            while(!wave.done()){
                const size_t budget=mode==3?1:37;
                const auto used=wave.advance(budget,actual.data());
                assert(used>0&&used<=budget);assert(++calls<1000000);
            }
            assert(actual==oracle(nx,ny,nz,t,sources));++cases;
        }
    std::cout<<"PASS "<<cases<<" wave/oracle cases (width 1..129, sparse/dense, opaque emitters, duplicate seeds, budgets 1/37)\n";
}
static void sky_wave_tests(){
    std::mt19937 rng(402194);size_t cases=0;
    for(size_t nx:{1u,31u,32u,63u,64u,65u,129u})
        for(size_t ny:{1u,3u,97u})for(size_t nz:{1u,5u}){
            Light_Block_Wave wave(nx,ny,nz,true);
            const size_t n=nx*ny*nz;
            for(int mode=0;mode<5;++mode){
                wave.reset();std::vector<uint8_t> t(n),sources(n),actual(n);
                for(size_t i=0;i<n;++i){
                    t[i]=mode==0||rng()%5!=0;
                    if(t[i])wave.transparent(i%nx,i/(nx*nz),i/nx%nz);
                    // Include opaque sources, overlapping levels, weak-only
                    // and source-free cases, plus a top-to-bottom shaft.
                    if(mode==0&&i/(nx*nz)==ny-1&&i%nx==nx/2)sources[i]=15;
                    else if(mode==1&&rng()%37==0)sources[i]=uint8_t(rng()%16);
                    else if(mode==2&&rng()%3==0)sources[i]=15;
                    else if(mode==3&&rng()%31==0)sources[i]=uint8_t(rng()%15);
                    wave.seed_index(i,sources[i]);
                }
                size_t steps=0;
                while(!wave.done()){
                    const size_t budget=mode==1?1:mode==2?17:64;
                    const size_t used=wave.advance(budget,actual.data());
                    assert(used&&used<=budget);assert(++steps<10000000);
                }
                assert(actual==oracle(nx,ny,nz,t,sources,true));++cases;
            }
        }
    std::cout<<"PASS "<<cases<<" sky wave/oracle cases (zero-loss down, resets, widths 1..129, budgets 1/17/64)\n";
}
static void live_sky_tests(){
    std::mt19937 rng(72341);size_t cases=0;
    // Isolated resident boxes: compare live sliced calculation against the
    // independent oracle, with negative positions and varied shell budgets.
    for(size_t nx:{1u,31u,65u})for(size_t ny:{2u,35u})for(size_t nz:{1u,7u})for(int mode=0;mode<4;++mode){
        constexpr int bx=-67,by=-13,bz=-29;
        const size_t n=nx*ny*nz;
        std::vector<int> tops(nx*nz,by-1);
        std::vector<uint8_t> t(n),sources(n),actual(n);
        for(size_t i=0;i<n;++i){
            t[i]=mode==0|| (mode!=3&&rng()%7!=0);
            if(!t[i])tops[i%(nx*nz)]=by+int(i/(nx*nz));
            actual[i]=uint8_t(rng()%16);
        }
        for(size_t i=0;i<n;++i)if(by+int(i/(nx*nz))>tops[i%(nx*nz)])sources[i]=15;
        const auto expected=oracle(nx,ny,nz,t,sources,true);
        auto idx=[&](int x,int y,int z){return (size_t(y-by)*nz+size_t(z-bz))*nx+size_t(x-bx);};
        auto probe=[&](int x,int y,int z)->Cooperative_Local_Sky_Light::Sample{
            if(x<bx||x>=bx+int(nx)||y<by||y>=by+int(ny)||z<bz||z>=bz+int(nz))return {};
            const auto i=idx(x,y,z);return {true,t[i]!=0,actual[i]};
        };
        auto height=[&](int x,int z){return tops[size_t(z-bz)*nx+size_t(x-bx)];};
        size_t writes=0;
        auto publish=[&](int x,int y,int z,uint8_t l){auto& v=actual[idx(x,y,z)];assert(v!=l);v=l;++writes;};
        Cooperative_Local_Sky_Light queue;
        const Cooperative_Local_Sky_Light::Box box{bx,by,bz,bx+int(nx)-1,by+int(ny)-1,bz+int(nz)-1};
        for(int repeat=0;repeat<2;++repeat){
            queue.enqueue({-3,-1,-1},box);writes=0;size_t steps=0;
            const size_t budget=mode==0?1:mode==1?17:mode==2?64:8192;
            while(!queue.empty()){
                const size_t used=queue.advance(budget,std::chrono::steady_clock::time_point::max(),probe,height,publish);
                assert(used<=budget);assert(++steps<1000000);
            }
            assert(actual==expected);if(repeat)assert(writes==0);
        }
        ++cases;
    }
    // A level-15 shell ray enters a shaded box from above, leaves its
    // bottom, travels sideways outside, and re-enters below an opaque cell.
    // The sparse exterior path must still update both sides of the boundary.
    {
        constexpr size_t nx=3,ny=80,nz=1,n=nx*ny*nz;
        std::vector<uint8_t> t(n,1),sources(n),actual(n);
        for(size_t y=0;y<ny;++y)t[y*nx+2]=0;
        t[40*nx+1]=0;sources[79*nx]=15;actual[79*nx]=15;
        const auto expected=oracle(nx,ny,nz,t,sources,true);
        Cooperative_Local_Sky_Light q;q.enqueue({0,0,0},{0,20,0,0,78,0});
        auto probe=[&](int x,int y,int z)->Cooperative_Local_Sky_Light::Sample{
            if(x<0||x>=int(nx)||y<0||y>=int(ny)||z!=0)return {};
            const auto i=size_t(y)*nx+size_t(x);return {true,t[i]!=0,actual[i]};
        };
        size_t steps=0;while(!q.empty()){
            const auto used=q.advance(11,std::chrono::steady_clock::time_point::max(),probe,
                [](int,int){return 100;},[&](int x,int y,int,uint8_t l){actual[size_t(y)*nx+size_t(x)]=l;});
            assert(used<=11);assert(++steps<100000);
        }
        assert(actual==expected);++cases;
    }
    std::cout<<"PASS "<<cases<<" live sky/oracle cases (negative coordinates, repeat without writes, exterior shell)\n";
}
// Exterior propagation over many signed chunk boundaries. All initial
// sources touch the upper shell; the oracle runs over the entire world.
static void exterior_sky_tests(){
    std::mt19937 rng(701221);size_t cases=0;
    for(int nx:{7,34,67})for(int ny:{9,72})for(int mode=0;mode<4;++mode){
        constexpr int nz=5,bx=-65,by=-35,bz=-33;
        const size_t n=size_t(nx)*ny*nz;
        std::vector<uint8_t> t(n,1),sources(n),actual(n);
        auto idx=[&](int x,int y,int z){return (size_t(y)*nz+z)*nx+x;};
        for(int y=0;y<ny-2;++y)for(int z=0;z<nz;++z)for(int x=0;x<nx;++x)
            t[idx(x,y,z)]=mode==0||rng()%9!=0;
        for(int x=1;x<nx-1;++x)for(int z=1;z<nz-1;++z)
            if(mode==0||mode==2||rng()%3==0)sources[idx(x,ny-1,z)]=mode==3?uint8_t(2+rng()%14):15;
        actual=sources;
        const auto expected=oracle(nx,ny,nz,t,sources,true);
        Cooperative_Local_Sky_Light q;q.enqueue({0,0,0},{bx+1,by+ny/2,bz+1,bx+nx-2,by+ny-2,bz+nz-2});
        auto probe=[&](int x,int y,int z)->Cooperative_Local_Sky_Light::Sample{
            x-=bx;y-=by;z-=bz;
            if(x<0||x>=nx||y<0||y>=ny||z<0||z>=nz)return {};
            auto i=idx(x,y,z);return {true,t[i]!=0,actual[i]};
        };
        const size_t budget=mode==1?1:mode==2?17:4096;
        size_t steps=0,writes=0;
        while(!q.empty()){
            const auto used=q.advance(budget,std::chrono::steady_clock::time_point::max(),probe,
                [](int,int){return 1000;},[&](int x,int y,int z,uint8_t l){
                    const auto i=idx(x-bx,y-by,z-bz);assert(actual[i]!=l);actual[i]=l;++writes;
                });
            assert(used<=budget);assert(++steps<2000000);
        }
        assert(actual==expected);assert(writes>0);++cases;
    }
    // Dense and sparse SIMD update, including all partial-row lengths.
    for(unsigned count=1;count<=32;++count)for(unsigned r=0;r<32;++r){
        std::array<uint8_t,32> a{},b{};for(auto& v:a)v=uint8_t(rng()%16);b=a;
        const uint32_t mask=rng();const uint8_t level=uint8_t(rng()%16);uint32_t want=0;
        for(unsigned i=0;i<count;++i)if((mask&(1u<<i))&&b[i]<level){b[i]=level;want|=1u<<i;}
        assert(Light_DOD::raise_masked_row(a.data(),mask,level,count)==want);assert(a==b);++cases;
    }
    std::cout<<"PASS "<<cases<<" exterior sky/oracle and masked row cases (signed seams, downward rays, sliced publication)\n";
}
static void grid_tests(){
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    std::mt19937 rng(3477);size_t cases=0;
    for(int base:{-256,0,96,1024})for(int mode=0;mode<6;++mode){
        Chunk_Light_Grid grid;
        if(mode==1)grid.fill(15);
        if(mode==2)grid.fill(7);
        if(mode==3||mode==4){
            std::array<uint32_t,N*N> init{};
            for(auto& c:init)c=mode==3?rng()%(H+1):H/2;
            grid.set_initial_direct_sky(init,base);
        }
        if(mode==5)for(int i=0;i<500;++i)grid.set_block(rng()%N,rng()%H,rng()%N,rng()%16);
        std::array<int16_t,N*N> tops{};
        for(auto& c:tops)c=int16_t(base+int(rng()%(H+6))-3);
        std::vector<uint8_t> old(grid.voxel_count),actual(old.size()),expected(old.size());
        for(int repeat=0;repeat<3;++repeat){
            grid.unpack(old.data());expected=old;
            std::array<bool,6> wanted{},faces{};bool changed=false;
            for(int y=0;y<H;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x){
                if(base+y<Config::world_min_y||base+y>Config::world_max_y)continue;
                const size_t i=(y*N+z)*N+x;
                expected[i]=uint8_t((old[i]&15)|(base+y>tops[z*N+x]?240:0));
                if(expected[i]==old[i])continue;
                changed=true;wanted[0]|=x==0;wanted[1]|=x==N-1;wanted[2]|=y==0;wanted[3]|=y==H-1;wanted[4]|=z==0;wanted[5]|=z==N-1;
            }
            const auto mem=grid.memory_bytes();
            assert(grid.replace_direct_sky(tops,base,faces)==changed);
            assert(wanted==faces);grid.unpack(actual.data());assert(actual==expected);
            if(!changed)assert(mem==grid.memory_bytes());
            if(repeat==1)for(auto& c:tops)c=int16_t(base+int(rng()%(H+6))-3);
            ++cases;
        }
        for(uint8_t level:{0,15,7,7}){
            grid.unpack(old.data());expected=old;std::array<bool,6> wanted{},faces{};bool changed=false;
            for(int y=0;y<H;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x){
                const size_t i=(y*N+z)*N+x;expected[i]=uint8_t((old[i]&15)|(level<<4));
                if(old[i]==expected[i])continue;
                changed=true;wanted[0]|=x==0;wanted[1]|=x==N-1;wanted[2]|=y==0;wanted[3]|=y==H-1;wanted[4]|=z==0;wanted[5]|=z==N-1;
            }
            assert(grid.fill_sky(level,&faces)==changed);assert(wanted==faces);grid.unpack(actual.data());assert(actual==expected);++cases;
        }
    }
    std::cout<<"PASS "<<cases<<" grid/oracle cases (compact/dense, exact faces, partial world-top, no-op, preserved block nibble)\n";
}
int main(){wave_tests();sky_wave_tests();live_sky_tests();exterior_sky_tests();grid_tests();}
