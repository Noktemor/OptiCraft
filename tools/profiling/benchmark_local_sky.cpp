#include "world/lighting/Cooperative_Local_Sky_Light.h"
#include <chrono>
#include <iostream>
#include <random>
#include <algorithm>
#include <vector>
using C=std::chrono::steady_clock;
int main(){for(int n:{31,62,97})for(int mode:{0,1,2}){
 int h=32; size_t count=size_t(n)*n*h; std::mt19937 r(245);
 std::vector<uint8_t> t(count,1),lights(count);std::vector<int> tops(n*n,-1);
 auto idx=[&](int x,int y,int z){return (size_t(y)*n+z)*n+x;};
 for(int z=0;z<n;++z)for(int x=0;x<n;++x){int top=mode==0?-1:mode==1?15:int(r()%20);tops[z*n+x]=top;
 for(int y=0;y<=top;++y)t[idx(x,y,z)]=mode==1?(y!=top):(r()%5!=0&&y!=top);}
 std::vector<double> times;uint64_t checksum=0;
 for(int trial=0;trial<21;++trial){std::fill(lights.begin(),lights.end(),0);Cooperative_Local_Sky_Light s;s.enqueue({0,0,0},{0,0,0,n-1,h-1,n-1});auto start=C::now();while(!s.empty())s.advance(8192,C::now()+std::chrono::seconds(5),[&](int x,int y,int z)->Cooperative_Local_Sky_Light::Sample{if(x<0||x>=n||z<0||z>=n||y<0||y>=h)return {};auto i=idx(x,y,z);return {true,bool(t[i]),lights[i]};},[&](int x,int z){return tops[z*n+x];},[&](int x,int y,int z,uint8_t v){lights[idx(x,y,z)]=v;});auto elapsed=std::chrono::duration<double,std::milli>(C::now()-start).count();if(trial)times.push_back(elapsed);}
 for(auto l:lights)checksum=checksum*31+l;std::sort(times.begin(),times.end());std::cout<<n<<" "<<mode<<" "<<times[times.size()/2]<<" "<<checksum<<"\n";
 }}
