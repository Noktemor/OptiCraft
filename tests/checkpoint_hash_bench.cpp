#include "world/storage/Checkpoint_Integrity.h"
#include <chrono>
#include <iostream>
#include <algorithm>
int main(int argc,char** argv){
 if(argc!=2)return 2;std::array<double,5> ms{};uint64_t digest=0;
 for(auto& t:ms){const auto start=std::chrono::steady_clock::now();auto h=Checkpoint_Integrity::snapshot(argv[1]);if(!h)return 1;digest=h->tree;t=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
 std::sort(ms.begin(),ms.end());std::cout<<"median_ms="<<ms[2]<<" digest="<<std::hex<<digest<<'\n';
}
