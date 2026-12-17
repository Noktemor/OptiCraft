// Compile the production ownership policy and Chunk sky mutation bodies on a
// limited test stand; the actual compact light grid is used unchanged.
#include "rendering/vulkan/streaming/OwnedWorldStartup.h"
#include "world/lighting/Chunk_Light_Grid.h"
#include "world/lighting/Resolved_Sky_Proof.h"
#include <iostream>
struct Chunk {
    Chunk_Light_Grid m_block_light;
    std::optional<Resolved_Sky_Proof::Live_Proof> m_resolved_sky_direct_proof;
#include "sky_mutations.inc"
};
int main(){
    using OptiCraft::Vulkan::ownedWorldRequested;
    int pass=0,total=0;
    auto check=[&](bool ok,const char* label){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    check(!ownedWorldRequested(nullptr,nullptr),"default CPU authority");
    check(!ownedWorldRequested(nullptr,"1"),"GPU accelerator master does not enable GPU-owned lighting");
    check(!ownedWorldRequested("0","1"),"explicit GPU-owned opt-out");
    check(!ownedWorldRequested("off",nullptr),"off remains disabled");
    check(!ownedWorldRequested("yes",nullptr),"ambiguous option does not enable independent lighting");
    check(!ownedWorldRequested("1",nullptr),"retired legacy flag cannot enable GPU ownership");
    check(!ownedWorldRequested("1","1"),"material accelerator cannot enable GPU ownership");
    check(!ownedWorldRequested("1","0")&&!ownedWorldRequested("1","off"),"master switch overrides diagnostic");
    Chunk c;std::array<bool,6> faces{};
    const Resolved_Sky_Proof::Live_Proof proof{{12,34},true};
    c.m_resolved_sky_direct_proof=proof;
    c.set_sky_light(3,4,5,0);
    check(c.m_resolved_sky_direct_proof==proof,"identical cell update preserves proof");
    c.set_sky_light(3,4,5,16);
    check(c.m_resolved_sky_direct_proof==proof,"masked identical cell preserves proof");
    c.set_sky_light(3,4,5,15);
    check(!c.m_resolved_sky_direct_proof&&c.m_block_light.get_sky(3,4,5)==15,"changed cell invalidates proof");
    c.m_resolved_sky_direct_proof=proof;
    check(c.set_all_sky_light(15,faces)&&!c.m_resolved_sky_direct_proof,"bulk change invalidates proof");
    c.m_resolved_sky_direct_proof=proof;
    check(!c.set_all_sky_light(15,faces)&&c.m_resolved_sky_direct_proof==proof&&std::none_of(faces.begin(),faces.end(),[](bool f){return f;}),"identical bulk update preserves proof");
    std::array<int16_t,1024> tops;tops.fill(-1);
    check(!c.replace_direct_sky(tops,0,faces)&&c.m_resolved_sky_direct_proof==proof,"identical direct replacement preserves proof");
    tops[0]=12;
    check(c.replace_direct_sky(tops,0,faces)&&!c.m_resolved_sky_direct_proof&&c.m_block_light.get_sky(0,12,0)==0,"changed direct replacement invalidates proof");
    c.m_resolved_sky_direct_proof=proof;
    check(!c.replace_direct_sky(tops,0,faces)&&c.m_resolved_sky_direct_proof==proof,"identical compact cutoffs preserve proof");
    check(!c.replace_direct_sky({},0,faces)&&c.m_resolved_sky_direct_proof==proof,"invalid empty request does not mutate proof");
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass==total?0:1;
}
