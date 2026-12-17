#include "world/lighting/Cooperative_Local_Block_Light.h"
#include <chrono>
#include <vector>
#include <iostream>
#include <algorithm>
int main(){using Clock=std::chrono::steady_clock;for(int n:{31,62})for(int mode:{0,1,2}){
 const int count=n*n*n;std::vector<uint8_t> emissions(count),light(count),transparent(count,1);std::vector<double> ts;
 for(int i=0;i<count;++i){if(mode==2&&i%17==0)emissions[i]=15;if(i%19==0)transparent[i]=0;}
 if(mode==1)emissions[count/2]=15;
 for(int iter=0;iter<31;++iter){std::fill(light.begin(),light.end(),0);Cooperative_Local_Block_Light s;s.enqueue({0,0,0},{0,0,0,n-1,n-1,n-1});auto start=Clock::now();while(!s.empty())s.advance(8192,Clock::time_point::max(),[&](int x,int y,int z)->Cooperative_Local_Block_Light::Sample{if(x<0||y<0||z<0||x>=n||y>=n||z>=n)return {};const int i=(y*n+z)*n+x;return {true,bool(transparent[i]),emissions[i],light[i]};},[&](int x,int y,int z,uint8_t v){light[(y*n+z)*n+x]=v;});if(iter)ts.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());}
 std::sort(ts.begin(),ts.end());uint64_t hash=0;for(auto v:light)hash=hash*131+v;std::cout<<n<<" "<<mode<<" "<<ts[ts.size()/2]<<" "<<hash<<"\n";
 }}
