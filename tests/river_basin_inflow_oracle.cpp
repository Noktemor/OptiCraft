#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <queue>
#include <random>
#include <vector>
int main(){
 std::mt19937 rng(31337);uint64_t checks=0,hash=1469598103934665603ULL;
 constexpr int dx[]={-1,0,1,-1,1,-1,0,1},dz[]={-1,-1,-1,0,0,1,1,1};
 for(int trial=0;trial<4096;++trial){
  const int n=8+int(rng()%85),count=n*n;
  std::vector<int> p(count,-1),dir(count,-1),pop;
  std::vector<uint16_t> area(count,1);
  std::vector<int> ground(count);for(auto& h:ground)h=int(rng()%128)-64;
  using Node=std::pair<int,int>;std::priority_queue<Node,std::vector<Node>,std::greater<Node>> q;
  for(int i=0;i<count;++i){int x=i%n,z=i/n;if(!x||!z||x==n-1||z==n-1||ground[i]<-48){p[i]=dir[i]=-2;q.push({ground[i],i});}}
  while(!q.empty()){
   auto [h,i]=q.top();q.pop();pop.push_back(i);
   for(int d=0;d<8;++d){int x=i%n+dx[d],z=i/n+dz[d];if(x<0||x>=n||z<0||z>=n)continue;
    int j=z*n+x;if(p[j]!=-1)continue;p[j]=i;dir[j]=7-d;q.push({std::max(h,ground[j]),j});
   }
  }
  for(auto it=pop.rbegin();it!=pop.rend();++it)if(p[*it]>=0)area[p[*it]]+=area[*it];
  std::vector<int> basin(count,-1),members;
  const int density=trial%100;
  for(int i=0;i<count;++i)if(int(rng()%100)<density){basin[i]=int(rng()%24);members.push_back(i);}
  std::vector<int> a(24),b(24),c(24);
  for(int i=0;i<count;++i)if(p[i]>=0){int k=basin[p[i]];if(k>=0&&k!=basin[i])a[k]+=area[i];}
  for(int i:members){
    for(int d=0;d<8;++d){int x=i%n+dx[d],z=i/n+dz[d];if(x<0||x>=n||z<0||z>=n)continue;
     int j=z*n+x,k=basin[i];if(basin[j]==k)continue;
     if(p[j]==i)b[k]+=area[j];if(dir[j]==7-d)c[k]+=area[j];
    }
  }
  assert(a==b&&a==c);for(auto x:a){hash=(hash^uint64_t(x))*1099511628211ULL;}
  checks+=count;
 }
 std::cout<<"D8 INVERSE BASIN EXACT "<<checks<<" nodes hash "<<hash<<" PASS\n";
}
