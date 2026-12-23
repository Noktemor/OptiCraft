#include "world/storage/Packed_Block_Rle.h"
#include <cassert>
#include <iostream>
#include <random>
#include <cstring>
using Packed_Block_Rle::Result;
std::vector<uint8_t> old_rle(const std::vector<uint16_t>& src){
 std::vector<uint8_t> out;
 for(size_t i=0;i<src.size();){
  size_t len=1;
  while(i+len<src.size()&&src[i+len]==src[i]&&len<65535)++len;
  uint8_t bytes[2];std::memcpy(bytes,&src[i],2);out.push_back(bytes[0]);out.push_back(bytes[1]);out.push_back(uint8_t(len));out.push_back(uint8_t(len>>8));i+=len;
 }
 return out;
}
int main(){
 std::mt19937 r(91823);size_t rles=0,raws=0,checks=0;
 for(unsigned bits:{0u,1u,2u,4u,8u,16u})for(int pattern=0;pattern<6;++pattern)for(int repeat=0;repeat<24;++repeat){
  size_t count=repeat%4==0?1+r()%70000:32768;
  const size_t palCount=bits?std::min<size_t>(size_t(1)<<bits,97):1;
  std::vector<uint16_t> palette(palCount);
  for(auto& id:palette)id=uint16_t(r()); // may intentionally contain duplicate IDs
  std::vector<uint64_t> words(bits?(count+64/bits-1)/(64/bits):0);
  std::vector<uint16_t> flat(count);
  size_t index=0;
  for(size_t i=0;i<count;++i){
   if(pattern==0)index=0;
   else if(pattern==1)index=i%palCount;
   else if(pattern==2)index=r()%palCount;
   else if(pattern==3&&i%257==0)index=r()%palCount;
   else if(pattern==4&&(i%31==0||i%64==0))index=r()%palCount;
   else if(pattern==5&&i%65536==0)index=r()%palCount;
   if(bits)words[i/(64/bits)]|=uint64_t(index)<<(i%(64/bits)*bits);
   flat[i]=palette[index];
  }
  const auto old=old_rle(flat);std::vector<uint8_t> actual;
  const auto result=Packed_Block_Rle::encode(bits,palette,words,count,actual);
  if(old.size()<flat.size()*2){assert(result==Result::Rle&&actual==old);++rles;}
  else{assert(result==Result::Raw);++raws;}
  checks+=count;
 }
 std::cout<<"RLE "<<rles<<" RAW "<<raws<<" exact IDs "<<checks<<" PASS\n";
}
