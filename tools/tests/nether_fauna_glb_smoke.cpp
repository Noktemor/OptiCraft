#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#include <array>
#include <cstring>
#include <iostream>
#include <string>
int main(){
    constexpr std::array<const char*,5> names{"emberback","bloodroot_fang","azure_phantom","echo_wailer","basalt_hopper"};
    for(auto name:names){
        const auto path="assets/mobs/nether_"+std::string(name)+".glb";
        cgltf_options options{};cgltf_data* model=nullptr;
        auto rc=cgltf_parse_file(&options,path.c_str(),&model);
        if(rc!=cgltf_result_success || !model){std::cerr<<"parse failed: "<<path<<" code="<<int(rc)<<'\n';return 1;}
        rc=cgltf_load_buffers(&options,model,path.c_str());
        const auto valid=rc==cgltf_result_success?cgltf_validate(model):rc;
        if(valid!=cgltf_result_success || model->skins_count!=1 || model->animations_count<4 || model->images_count!=1){
            std::cerr<<"invalid rig: "<<path<<" code="<<int(valid)<<'\n';cgltf_free(model);return 2;
        }
        bool idle=false,walk=false,run=false,attack=false;
        for(size_t i=0;i<model->animations_count;++i){
            if(!model->animations[i].name)continue;
            idle|=!std::strcmp(model->animations[i].name,"Idle");
            walk|=!std::strcmp(model->animations[i].name,"Walk");
            run|=!std::strcmp(model->animations[i].name,"Run");
            attack|=!std::strcmp(model->animations[i].name,"Attack");
        }
        if(!(idle&&walk&&run&&attack)){std::cerr<<"missing clips: "<<path<<'\n';cgltf_free(model);return 3;}
        std::cout<<path<<" OK\n";
        cgltf_free(model);
    }
}
