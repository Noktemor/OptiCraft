#include "world/generation/River_Unvisited_Rows.h"
#include "world/generation/River_Seed_Rows.h"
#include <array>
#include <bit>
#include <cassert>
#include <iostream>
#include <random>
#include <vector>

template<int Side>size_t check(){
    River_Unvisited_Rows<Side> rows;
    std::vector<bool> hidden(static_cast<size_t>(Side)*static_cast<size_t>(Side),true);
    constexpr int dx[8]={-1,0,1,-1,1,-1,0,1},dz[8]={-1,-1,-1,0,0,1,1,1};
    size_t checks=0;
    auto reference=[&](int x,int z){
        unsigned mask=0;
        for(int d=0;d<8;++d){
            int xx=x+dx[d],zz=z+dz[d];
            if(xx>=0&&zz>=0&&xx<Side&&zz<Side&&hidden[size_t(zz)*Side+xx])mask|=1u<<d;
        }
        assert(rows.neighbours(x,z)==mask);++checks;
    };
    for(int z=0;z<Side;++z)for(int x=0;x<Side;++x)reference(x,z);
    std::mt19937 rng(4973+Side);
    for(int i=0;i<Side*Side*3;++i){
        const int x=int(rng()%Side),z=int(rng()%Side);
        hidden[size_t(z)*Side+x]=false;rows.discover(x,z);
        for(int d=0;d<8;++d)if(x+dx[d]>=0&&z+dz[d]>=0&&x+dx[d]<Side&&z+dz[d]<Side)reference(x+dx[d],z+dz[d]);
        reference(x,z);
    }
    for(int z=0;z<Side;++z)for(int x=0;x<Side;++x){rows.discover(x,z);hidden[size_t(z)*Side+x]=false;}
    for(int z=0;z<Side;++z)for(int x=0;x<Side;++x)reference(x,z);
    return checks;
}
template<int N> uint64_t check_seeds(){
 std::mt19937 rng(42+N);std::vector<uint16_t> rank(N*N);uint64_t checked=0;
 for(int k=0;k<60;++k){
  for(auto& x:rank)x=k%5==0?0:k%5==1?65535:k%5==2?uint16_t(rng()%64):uint16_t(rng());
  int64_t sea=k%6==0?-1:k%6==1?65536:k%6==2?0:k%6==3?65535:k%6==4?32:32767;
  std::vector<std::pair<int,bool>> want,actual;
  for(int z=0;z<N;++z)for(int x=0;x<N;++x){
    bool edge=x==0||z==0||x==N-1||z==N-1;
    int i=z*N+x;bool isSea=rank[i]<=sea;
    if(edge||isSea){bool inner=!edge&&isSea;
      if(inner)for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx)inner&=rank[(z+dz)*N+x+dx]<=sea;
      want.emplace_back(i,inner);
    }
    ++checked;
  }
  River_Seed_Rows<N> rows(rank.data(),sea);
  River_Unvisited_Rows<N> unvisited;
  rows.for_each([&](int x,int z,bool inside){actual.emplace_back(z*N+x,inside);},[&](int z,int w,uint64_t bits){unvisited.discover_word(z,w,bits);});
  for(int z=0;z<N;++z)for(int x=0;x<N;++x){
   int dx[8]={-1,0,1,-1,1,-1,0,1},dz[8]={-1,-1,-1,0,0,1,1,1};unsigned mask=0;
   for(int d=0;d<8;++d){int xx=x+dx[d],zz=z+dz[d];if(xx>0&&zz>0&&xx<N-1&&zz<N-1&&rank[zz*N+xx]>sea)mask|=1u<<d;}
   assert(unvisited.neighbours(x,z)==mask);
  }
  assert(want==actual);
 }
 return checked;
}
int main(){
    const size_t count=check<1>()+check<2>()+check<63>()+check<64>()+check<65>()+check<127>()+check<128>()+check<129>()+check<193>();
    std::cout<<"exact unvisited masks "<<count<<" cases incl word seams and borders PASS\n";
    auto n=check_seeds<1>()+check_seeds<2>()+check_seeds<15>()+check_seeds<16>()+check_seeds<17>()+check_seeds<63>()+check_seeds<64>()+check_seeds<65>()+check_seeds<127>()+check_seeds<128>()+check_seeds<129>()+check_seeds<193>();
    std::cout<<"exact ordered sea/border seed and frontier "<<n<<" cells PASS\n";
}
