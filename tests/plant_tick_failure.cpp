#define OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
#include "plant_index_failure.cpp"
#undef OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
int main(){
    const glm::ivec3 soil{5,1,5},crop{5,2,5},comp{7,2,7};
    for(int f=0;f<40;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});plant_fixture(w,crop,Block_Types::Wheat_Crop_2,Block_Types::Farmland);
        Crop_Manager c;c.deserialize("5 2 5 0 179 240\nF 5 1 5 0 100 0\n");std::vector<glm::ivec3> changed;
        fault(f,[&]{c.update(2,w,changed);});
        bool mature=w.blocks.at(crop)==Block_Types::Wheat_Crop_3;
        check(mature?(c.size()==0&&changed.size()==1):(c.size()==1&&changed.empty()),"maturity commit and notification");
        c.update(2,w,changed);check(w.blocks.at(crop)==Block_Types::Wheat_Crop_3&&c.size()==0,"maturity retry");
    }
    for(int f=0;f<40;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland_Wet;Crop_Manager c;c.deserialize("F 5 1 5 1 0 0\n");std::vector<glm::ivec3> changed;
        fault(f,[&]{c.update(1,w,changed);});
        bool dry=w.blocks.at(soil)==Block_Types::Farmland;
        check(dry?(changed.size()==1&&c.serialize().find("F 5 1 5 0 ")!=std::string::npos):(changed.empty()&&c.serialize().find("F 5 1 5 1 ")!=std::string::npos),"drying atomic state and notification");
        c.update(2,w,changed);check(w.blocks.at(soil)==Block_Types::Farmland,"drying retry");
    }
    for(int f=0;f<40;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[comp]=Block_Types::Composter;w.meta[comp]=7;Crop_Manager c;c.deserialize("M 7 2 7 0.5\n");std::vector<glm::ivec3> changed;
        fault(f,[&]{c.update(1,w,changed);});
        bool ready=w.meta.at(comp)==8;
        check(ready?(changed.size()==1&&c.serialize().empty()):(changed.empty()&&!c.serialize().empty()),"composter commit and notification");
        Crop_Manager restored;restored.deserialize(c.serialize());restored.update(1,w,changed);
        check(w.meta.at(comp)==8&&restored.serialize().empty(),"composter recovery after save/reload");
    }
    for(int f=0;f<40;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[comp]=Block_Types::Composter;w.meta[comp]=0;Crop_Manager c;auto result=Crop_Manager::Compost_Result::Ignored;
        fault(f,[&]{result=c.use_composter(comp,Block_Types::Wheat,w);});
        check((result==Crop_Manager::Compost_Result::Fed&&w.meta.at(comp)==1)||(result==Crop_Manager::Compost_Result::Ignored&&w.meta.at(comp)==0),"feeding fault consistency");
    }
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[comp]=Block_Types::Composter;w.meta[comp]=7;Crop_Manager c;c.deserialize("M 7 2 7 0.1\n");std::vector<glm::ivec3> changed;w.reject_edit=true;c.update(1,w,changed);Crop_Manager restored;restored.deserialize(c.serialize());w.reject_edit=false;restored.update(1,w,changed);check(w.meta.at(comp)==8,"expired rejected timer persists through save");}
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[comp]=Block_Types::Composter;w.meta[comp]=8;Crop_Manager c;w.reject_edit=true;check(c.use_composter(comp,Block_Types::Air,w)==Crop_Manager::Compost_Result::Ignored&&w.meta.at(comp)==8,"collection rejection");w.reject_edit=false;check(c.use_composter(comp,Block_Types::Air,w)==Crop_Manager::Compost_Result::Collected&&w.meta.at(comp)==0,"collection retry");}
    for(int f=0;f<40;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[comp]=Block_Types::Composter;w.meta[comp]=8;Crop_Manager c;auto result=Crop_Manager::Compost_Result::Ignored;
        fault(f,[&]{result=c.use_composter(comp,Block_Types::Air,w);});
        check((result==Crop_Manager::Compost_Result::Collected&&w.meta.at(comp)==0)||(result==Crop_Manager::Compost_Result::Ignored&&w.meta.at(comp)==8),"collection fault consistency");
    }
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland;Crop_Manager c;c.deserialize("F 5 1 5 0 0 19\n");std::vector<glm::ivec3> changed;w.reject_edit=true;c.update(2,w,changed);check(w.blocks.at(soil)==Block_Types::Farmland&&!c.serialize().empty()&&changed.empty(),"soil decay rejection");w.reject_edit=false;c.update(1,w,changed);check(w.blocks.at(soil)==Block_Types::Dirt&&c.serialize().empty(),"soil decay retry");}
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland;Crop_Manager c;c.deserialize("F 5 1 5 0 0 0\n");std::vector<glm::ivec3> changed;w.reject_edit=true;c.update(1,w,changed,true);check(w.blocks.at(soil)==Block_Types::Farmland&&c.serialize().find("F 5 1 5 0 ")!=std::string::npos,"rain hydration rejection");w.reject_edit=false;c.update(1,w,changed,true);check(w.blocks.at(soil)==Block_Types::Farmland_Wet&&c.serialize().find("F 5 1 5 7 ")!=std::string::npos,"rain hydration retry");}
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
