#include "world/lighting/Arrival_Source_Masks.h"
#include <cassert>
#include <random>
#include <vector>
#include <iostream>
int main(){
    using namespace Arrival_Source_Masks;
    std::array<uint16_t,volume> flat{};
    std::mt19937 rng(31337);
    auto e=[](unsigned id){return id==2||id==3;};
    auto t=[](unsigned id){return id==2||id==7;};
    for(int i=0;i<300;++i){
        for(auto& v:flat)v=i<10?i:rng()%256;
        const auto prepared=Prepared::make(std::span<const uint16_t>(flat),e,t);
        std::vector<uint16_t> a,b,ar,br;
        for(size_t k=0;k<flat.size();++k){if(e(flat[k]))ar.push_back(k);if(t(flat[k]))br.push_back(k);}
        Prepared::visit(prepared.emit,[&](uint16_t x){a.push_back(x);});
        Prepared::visit(prepared.torch,[&](uint16_t x){b.push_back(x);});
        assert(a==ar&&b==br&&a.size()==prepared.emitterCount&&b.size()==prepared.torchCount);
    }
    std::cout<<"300 exact source/torch volume cases PASS\n";
}
