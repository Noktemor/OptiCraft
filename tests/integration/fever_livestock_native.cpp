#include "mobs/Mob_Model.h"
#include "mobs/Mob.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <set>
#include <array>
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    for(const char* name:{"pig","cow"}){
        auto model=Mob_Model::create();const std::string path=std::string("assets/mobs/")+name+".glb";
        ck(model->load_from_file(path),"new GLB actual loader");
        ck(model->get_bones().size()==7,"original articulated joints");
        for(const char* clip:{"Idle","Walk"})ck(model->has_animation(clip),"new clip present");
        const auto asset=model->vulkan_asset();ck(asset&&!asset->vertices.empty()&&!asset->indices.empty()&&!asset->primitives.empty(),"native Vulkan mesh");
        const auto& tex=asset->textures.at(asset->primitives[0].texture);
        ck(tex.width==256&&tex.height>=48&&tex.rgba.size()==size_t(tex.width)*tex.height*4,"original pixel texture");
        std::set<std::array<unsigned char,3>> colors;
        for(size_t i=0;i<tex.rgba.size();i+=4)colors.insert({tex.rgba[i],tex.rgba[i+1],tex.rgba[i+2]});
        ck(colors.size()>20,"not solid-colored placeholder");
        for(const auto& v:asset->vertices){
            ck(v.uv[0]>=0&&v.uv[0]<=1&&v.uv[1]>=0&&v.uv[1]<=1,"valid top-down UV");
            ck(v.joints[0]>=0&&size_t(v.joints[0])<model->get_bones().size()&&v.weights[0]==1.f,"valid joint weights");
        }
        Mob live;ck(live.load(path),"actual animated mob instance");live.play_animation("Walk",true);live.update(.12f);live.update(.15f);live.play_animation("Idle",true);live.update(.17f);
        if(std::string(name)=="pig")for(const char* clip:{"Eat","Sleep","Happy"}){ck(model->has_animation(clip),"original pig clips");live.play_animation(clip,true);live.update(.2f);}
        std::cout<<"PASS "<<name<<" "<<asset->vertices.size()<<" vertices, "<<colors.size()<<" palette values and 2 sampled walk/idle clips\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
