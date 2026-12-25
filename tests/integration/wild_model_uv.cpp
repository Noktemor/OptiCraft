#include "mobs/Mob_Model.h"
#include "rendering/vulkan/entities/EntityDraw.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstring>
static void check(bool x,const char* message){if(!x)throw std::runtime_error(message);}
static bool white(const std::vector<uint8_t>& bytes,unsigned w,unsigned h,float u,float v){
    unsigned x=std::min(w-1,unsigned(std::max(0.f,u)*w)),y=std::min(h-1,unsigned(std::max(0.f,v)*h));
    const size_t i=(size_t(y)*w+x)*4;return bytes.at(i)==255&&bytes.at(i+1)==255&&bytes.at(i+2)==255;
}
int main(int argc,char**argv)try{
    check(argc==2,"old model directory required");
    size_t samples=0;
    for(const char* name:{"dappled_ocelot","ashen_wolf","dusk_harrow","nether_emberback","nether_bloodroot_fang","nether_azure_phantom","nether_echo_wailer","nether_basalt_hopper"}){
        const std::string suffix=std::string(name)+".glb";
        auto before=Mob_Model::create(),after=Mob_Model::create();
        check(before->load_from_file((std::filesystem::path(argv[1])/suffix).string())&&after->load_from_file("assets/mobs/"+suffix),"load both real engine GLB assets");
        auto bt=before->get_texture("albedo"),at=after->get_texture("albedo");
        check(bt&&at&&bt->model_rgba()==at->model_rgba(),"exact original albedo");
        const auto b=before->vulkan_asset(),a=after->vulkan_asset();
        check(b&&a&&b->vertices.size()==a->vertices.size()&&b->indices==a->indices,"exact topology");
        check(!a->primitives.empty()&&a->primitives[0].texture&&b->primitives[0].texture,"real not fallback texture");
        const auto& av=a->textures[a->primitives[0].texture];const auto& bv=b->textures[b->primitives[0].texture];
        check(av.rgba==bv.rgba&&av.width==bv.width&&av.height==bv.height,"same Vulkan albedo");
        const auto& cpu=after->get_cpu_vertices();
        for(size_t i=0;i<a->vertices.size();++i){
            const auto& old=b->vertices[i];const auto& now=a->vertices[i];
            check(!std::memcmp(old.position,now.position,sizeof old.position)&&!std::memcmp(old.normal,now.normal,sizeof old.normal)&&
                  !std::memcmp(old.joints,now.joints,sizeof old.joints)&&!std::memcmp(old.weights,now.weights,sizeof old.weights),"unchanged bind mesh");
            check(old.uv[0]==now.uv[0]&&std::abs(old.uv[1]+now.uv[1]-1.f)<1e-6f&&cpu[i].uv.x==now.uv[0]&&cpu[i].uv.y==now.uv[1],"shared CPU/Vulkan corrected UV");
            check(white(bv.rgba,bv.width,bv.height,old.uv[0],old.uv[1])&&!white(av.rgba,av.width,av.height,now.uv[0],now.uv[1]),"white old UV, colored corrected Vulkan sample");
            check(!white(at->model_rgba(),unsigned(at->get_width()),unsigned(at->get_height()),cpu[i].uv.x,cpu[i].uv.y),"colored corrected OpenGL source sample");
            ++samples;
        }
        std::cout<<"PASS "<<name<<" "<<a->vertices.size()<<" colored samples (GL/VK), original dimensions and skinning\n";
    }
    check(samples==4752,"all affected UVs validated");
    std::cout<<"PASS "<<samples<<" original UV vertices, GL and Vulkan CPU assets identical\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
