// Real Crop_Manager, fault-injected transactional world adapter.
#define OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
#include "plant_index_failure.cpp"
#undef OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
int main(){
    const glm::ivec3 soil{1,1,1},pos{1,2,1};
    for(int f=0;f<64;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,pos,Block_Types::Wheat_Crop_0,Block_Types::Farmland);
        Crop_Manager c;c.deserialize("1 2 1 0 12 240\nF 1 1 1 3 10 0\n");const auto old=c.serialize();
        std::vector<glm::ivec3> changed{{9,9,9}};bool ok=false;fault(f,[&]{ok=c.trample(soil,w,changed);});
        check(ok?(w.blocks.at(soil)==Block_Types::Dirt&&w.blocks.at(pos)==Block_Types::Air&&c.serialize().empty()&&changed.size()==3):
          (w.blocks.at(soil)==Block_Types::Farmland&&w.blocks.at(pos)==Block_Types::Wheat_Crop_0&&c.serialize()==old&&changed.size()==1),"trample allocation failure");
    }
    for(int f=0;f<64;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,pos,Block_Types::Carrot_Crop_0,Block_Types::Farmland_Wet);
        Crop_Manager c;bool ok=false;fault(f,[&]{ok=c.fertilize(pos,w);});
        const auto stage=Crop_Manager::stage_of(w.blocks.at(pos));
        check(ok?(stage>=1&&stage<=2&&c.size()==1&&crop_progress(c,1,2,1)>0&&c.serialize().find("F 1 1 1 ")!=std::string::npos):
          (stage==0&&c.serialize().empty()),"fertilize untracked crop allocation failure");
    }
    for(int f=0;f<64;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,pos,Block_Types::Wheat_Crop_2,Block_Types::Farmland);
        Crop_Manager c;c.deserialize("1 2 1 0 120 240\nF 1 1 1 0 100 0\n");const auto old=c.serialize();
        bool ok=false;fault(f,[&]{ok=c.fertilize(pos,w);});
        check(ok?(w.blocks.at(pos)==Block_Types::Wheat_Crop_3&&c.size()==0):
          (w.blocks.at(pos)==Block_Types::Wheat_Crop_2&&c.serialize()==old),"fertilize to maturity allocation failure");
    }
    for(int f=0;f<64;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,pos,Block_Types::Wheat_Crop_0,Block_Types::Farmland);
        Crop_Manager c;c.deserialize("1 2 1 0 12 240\nF 1 1 1 4 100 3\n");const auto old=c.serialize();
        bool ok=false;fault(f,[&]{ok=c.fertilize(pos,w);});const int stage=Crop_Manager::stage_of(w.blocks.at(pos));
        check(ok?(stage>=1&&stage<=2&&crop_progress(c,1,2,1)==60.f*stage&&c.serialize().find("F 1 1 1 4 100 3")!=std::string::npos):
          (stage==0&&c.serialize()==old),"fertilize tracked crop allocation failure");
    }
    std::cout<<"COMPARABLE "<<passed<<'/'<<total<<'\n';
    {Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,pos,Block_Types::Potato_Crop_0,Block_Types::Farmland);Crop_Manager c;std::vector<glm::ivec3> changed;w.reject_edit=true;
     check(!c.fertilize(pos,w)&&!c.trample(soil,w,changed)&&c.serialize().empty()&&changed.empty()&&w.blocks.at(pos)==Block_Types::Potato_Crop_0&&w.blocks.at(soil)==Block_Types::Farmland,"rejected transaction preserves both blocks and index");}
    {Chunk_Manager w;const glm::ivec3 boundary{1,32,1};w.loaded.insert({0,1,0});Crop_Manager c;std::vector<glm::ivec3> changed;
     check(!c.fertilize(boundary,w)&&!c.trample({1,31,1},w,changed)&&w.unloaded_reads==0,"unloaded supporting chunk rejected");}
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.loaded.insert({0,1,0});const glm::ivec3 lower{1,31,1},upper{1,32,1};plant_fixture(w,upper,Block_Types::Carrot_Crop_0,Block_Types::Farmland);Crop_Manager c;std::vector<glm::ivec3> changed;
     check(c.trample(lower,w,changed)&&w.blocks.at(lower)==Block_Types::Dirt&&w.blocks.at(upper)==Block_Types::Air&&changed.size()==2,"vertical boundary trample");}
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
