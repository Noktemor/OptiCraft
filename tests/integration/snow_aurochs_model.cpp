#include "mobs/Mob_Model.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char**argv)try{
    ck(argc==2,"asset path required");
    Mob_Model model;
    ck(model.load_from_file(argv[1]),"production GLB loader");
    const auto& vs=model.get_cpu_vertices();
    const auto& bones=model.get_bones();
    ck(bones.size()==7&&vs.size()>200,"expected authored seven-joint mesh");
    const auto tex=model.get_texture("albedo");
    const auto payload=model.vulkan_asset();
    ck(tex&&!tex->model_rgba().empty()&&payload&&payload->textures.size()>1&&
       payload->primitives.size()==1&&payload->primitives[0].texture!=0,
       "actual embedded pixel texture consumed by GL albedo and Vulkan immutable model asset");
    std::vector<glm::mat4> frames(bones.size(),glm::mat4(1.f));
    for(auto i:model.get_bone_eval_order()){
        const auto& b=bones.at(i);
        frames[i]=(b.parent_index<0?b.root_parent_transform:frames.at(b.parent_index))*
            glm::translate(glm::mat4(1.f),b.bind_translation)*glm::mat4_cast(b.bind_rotation)*glm::scale(glm::mat4(1.f),b.bind_scale);
        auto skin=frames[i]*b.inverse_bind_matrix;
        for(int row=0;row<4;++row)for(int col=0;col<4;++col)
            ck(std::abs(skin[col][row]-(col==row?1.f:0.f))<1.e-4f,"damaged inverse-bind orientation or origin");
    }
    glm::vec3 lo(1e15f),hi(-1e15f);
    for(const auto& v:vs){
        lo=glm::min(lo,v.position);hi=glm::max(hi,v.position);
        float sum=0;for(int k=0;k<4;++k){
            sum+=v.joint_weights[k];
            if(v.joint_weights[k]>.00001f)ck(v.joint_indices[k]>=0&&v.joint_indices[k]<int(bones.size()),"skin weight joint");
        }
        ck(std::abs(sum-1.f)<1.e-3f,"normalized skin weights");
    }
    const bool calf=std::string(argv[1]).find("_calf")!=std::string::npos;
    const auto want=calf?glm::vec3(.62186f,.8172f,1.181325f):glm::vec3(1.003f,1.362f,2.041f);
    ck(std::abs(lo.y)<1e-4f&&glm::length(hi-lo-want)<1.e-3f,"feet and requested bounds");
    float times[3]{};
    int count=0;
    for(auto s:{"Idle","Walk","Attack"}){
        const auto* clip=model.find_animation(s);
        ck(clip&&clip->duration>.2f&&!clip->channels.empty(),"runtime clip available with keys");
        times[count++]=clip->duration;
    }
    std::cout<<"PASS authored aurochs asset production-loaded: "<<vs.size()<<" verts, "<<model.get_cpu_indices().size()/3
             <<" tris, "<<bones.size()<<" joints, albedo "<<tex->get_width()<<'x'<<tex->get_height()
             <<"; Idle "<<times[0]<<"s / Walk "<<times[1]<<"s / Attack "<<times[2]<<"s; finite bounds "
             <<lo.x<<','<<lo.y<<','<<lo.z<<" -> "<<hi.x<<','<<hi.y<<','<<hi.z<<'\n';
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
