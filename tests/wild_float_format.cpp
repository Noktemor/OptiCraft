#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <locale>
#include <limits>
#include <random>
#include <sstream>
#include <string_view>
int main(){
 std::mt19937 rng(31337);std::ostringstream old;old.imbue(std::locale::classic());old<<std::setprecision(9);
 size_t checks=0;
 auto test=[&](float v){
  if(!std::isfinite(v))return;
  char text[64];const auto res=std::to_chars(text,text+64,double(v),std::chars_format::general,9);
  old.str("");old.clear();old<<v;
  if(res.ec!=std::errc{}||std::string_view(text,size_t(res.ptr-text))!=old.str()){
   std::cerr<<std::hex<<std::bit_cast<uint32_t>(v)<<std::dec<<" mismatch "<<old.str()<<" vs "<<std::string_view(text,size_t(res.ptr-text))<<"\n";std::exit(1);
  }++checks;
 };
 for(float v:{0.f,-0.f,1.f,-1.f,1e-6f,1e-5f,1e-4f,1e7f,1e8f,1e9f,std::numeric_limits<float>::min(),std::numeric_limits<float>::denorm_min(),std::numeric_limits<float>::max()})test(v);
 for(int i=0;i<1000000;++i)test(std::bit_cast<float>(uint32_t(rng())));
 std::cout<<"exact float formatting "<<checks<<" PASS\n";
}
