// Link to a completed Release build with tools/link_mesh_fixture.py, then
// run from the source root with a disposable output directory argument.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/storage/World_File.h"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>
int main(int argc,char** argv){
    using B=Block_Types;
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto& registry=Block_Registry::get_instance();
    const auto& stone=registry.get_properties(B::Stone);
    const auto& nest=registry.get_properties(B::Infested_Stone);
    assert(registry.get_block_id("Stone")==5);
    assert(registry.get_block_id("Stone Burrow")==1256);
    assert(stone.is_opaque==nest.is_opaque&&stone.is_solid==nest.is_solid&&
           stone.hardness==nest.hardness&&stone.blast_resistance==nest.blast_resistance&&
           stone.harvest_tier==nest.harvest_tier&&stone.effective_tool==nest.effective_tool&&
           stone.uv_top==nest.uv_top&&stone.uv_side==nest.uv_side&&stone.uv_bottom==nest.uv_bottom&&
           !nest.show_in_creative&&!nest.is_item&&nest.drop_id==0);
    const std::filesystem::path path(argv[1]);std::filesystem::create_directories(path);
    World_File old(path/"old.json"), active(path/"active.json");
    World_Settings st;st.seed=31337;st.generation_algorithm=9;
    assert(old.save(st));
    st.stone_borer_nests=true;
    assert(active.save(st));
    assert(old.load(st)&&!st.stone_borer_nests);
    assert(active.load(st)&&st.stone_borer_nests);
    World_Generator g("Classic",st.seed,Dimension_Id::Overworld);
    g.set_generation_algorithm(9);
    assert(!g.stone_borer_nests_enabled());
    const auto plan=g.expedition_dungeon(1,-3);
    assert(plan&&plan->x==392&&plan->y==45&&plan->z==-629&&plan->layout.stone_borer_nest_count==3);
    const auto count=[&](bool enabled,bool native){
        g.set_stone_borer_nests(enabled);
        std::size_t seen=0;
        for(int z=-20;z<=-18;++z)for(int x=12;x<=13;++x){
            std::vector<uint32_t> words;
            Generation_Overlay out(x,1,z,words,nullptr,nullptr,native);
            collect_generation_overlay(g,out);
            std::array<B,32768> cells{};
            for(uint32_t word:words){
                if(word&0x80000000u)continue;
                const auto id=word&0xffffu;
                if(id>=1256&&id!=1256)continue; // native scene candidates are not block IDs
                cells[(word>>16)&0x7fffu]=static_cast<B>(id);
            }
            seen+=std::count(cells.begin(),cells.end(),B::Infested_Stone);
            for(unsigned i=0;i<plan->layout.stone_borer_nest_count;++i){
                const auto& n=plan->layout.stone_borer_nests[i];
                const int wx=plan->x+n.x,wz=plan->z+n.z;
                if(wx/32!=x||(wz-31)/32!=z)continue;
                const auto index= ((plan->y+n.y-32)<<10) | ((wz-z*32)<<5) | (wx-x*32);
                assert(cells[index]==(enabled?B::Infested_Stone:B::Stone));
            }
        }
        return seen;
    };
    assert(count(false,false)==0&&count(true,false)==3);
    assert(count(false,true)==0&&count(true,true)==3);
    g.set_generation_algorithm(8);assert(!g.stone_borer_nests_enabled());
    g.set_generation_algorithm(9);g.set_dimension(Dimension_Id::Nether);assert(!g.stone_borer_nests_enabled());
    std::cout<<"Natural V9 dungeon; three matching CPU/native overlay cells; old world remains stone. Registry and world flag verified.\n";
}
