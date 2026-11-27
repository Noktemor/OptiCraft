#include "world/generation/Gpu_Village_Overlay_Catalog.h"
#include "world/generation/Structure_Pack.h"
#include <cassert>
#include <iostream>
#include <array>
int main(){
    auto& structures=Structure_Pack::instance();
    assert(structures.ready());
    Gpu_Village_Overlay_Catalog::Pack pack;
    assert(Gpu_Village_Overlay_Catalog::build(structures,pack));
    assert(pack.ready());
    constexpr std::array<int,4> counts{1053,1053,1089,539};
    int cursor=0;
    for(int i=0;i<4;++i){
        const auto& lo=pack.words[3*i],&hi=pack.words[3*i+1],&r=pack.words[3*i+2];
        assert(r.x==cursor && r.y==cursor+counts[i]);
        assert(lo.x<=hi.x&&lo.y<=hi.y&&lo.z<=hi.z);
        for(int j=r.x+1;j<r.y;++j){
            const auto& a=pack.words[12+j-1],&b=pack.words[12+j];
            assert(a.x<b.x || (a.x==b.x && (a.y<b.y||(a.y==b.y&&a.z<=b.z))));
        }
        cursor+=counts[i];
    }
    assert(pack.words.size()==size_t(12+cursor));
    auto old=pack.words.size();
    assert(Gpu_Village_Overlay_Catalog::build(structures,pack));
    assert(pack.words.size()==old);
    std::cout<<"Stage176: real Structure_Pack -> GPU village catalog 4 templates, stable sorted records PASS\n";
}
