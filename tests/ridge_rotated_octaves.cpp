#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
constexpr std::array<float,8> freqs{.00055f,.00075f,.00022f,.0018f,.0009f,.0022f,.012f,.00125f};
constexpr std::array<int,8> octaves{4,4,5,4,3,5,3,4};
struct R {float a,b;};
R rotate(float wx,float wz,float f){const float x=wx*f,z=wz*f;return {.8f*x-.6f*z,.6f*x+.8f*z};}
uint64_t checks=0;
void test(int32_t xx,int32_t zz){
    const float x=float(xx),z=float(zz);
    for(size_t k=0;k<freqs.size();++k){
        float f=freqs[k];auto a=rotate(x,z,f);
        for(int i=0;i<octaves[k];++i){
            const auto old=rotate(x,z,f);
            if(std::bit_cast<uint32_t>(a.a)!=std::bit_cast<uint32_t>(old.a)||std::bit_cast<uint32_t>(a.b)!=std::bit_cast<uint32_t>(old.b))
                throw std::runtime_error("rotation scaling mismatch");
            f*=2.f;a.a+=a.a;a.b+=a.b;++checks;
        }
    }
}
int main(){
    const std::array<int32_t,17> edges{INT32_MIN,INT32_MIN+1,-90000000,-16777217,-16777216,-65536,-33,-1,0,1,33,65536,16777216,16777217,90000000,INT32_MAX-1,INT32_MAX};
    for(auto x:edges)for(auto z:edges)test(x,z);
    std::mt19937 rng(31337);
    for(int i=0;i<1000000;++i)test(std::bit_cast<int32_t>(uint32_t(rng())),std::bit_cast<int32_t>(uint32_t(rng())));
    for(int i=-32768;i<32768;++i){test(i,i);test(i,-i);test(3*i,4*i);test(4*i,-3*i);}
    std::cout<<"exact rotated octave pairs "<<checks<<" PASS\n";
}
