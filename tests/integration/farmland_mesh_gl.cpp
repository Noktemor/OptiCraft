#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <array>
#include <set>
using B=Block_Types;
int main(int argc,char**argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1000,H=720;auto* win=glfwCreateWindow(W,H,"Farmland roots",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    {
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    std::vector<B> crops;for(int i=62;i<=69;++i)crops.push_back(B(i));for(int i=617;i<=620;++i)crops.push_back(B(i));for(int i=949;i<=956;++i)crops.push_back(B(i));for(int i=1060;i<=1063;++i)crops.push_back(B(i));
    for(unsigned i=0;i<crops.size();++i){const int x=2+2*(i%12),z=3+4*(i/12);blocks.set(x,9,z,B(59+i%3));blocks.set(x,10,z,crops[i]);}
    blocks.set(2,9,12,B::Dirt);blocks.set(2,10,12,B::Wheat_Crop_3);
    blocks.set(4,9,12,B::Farmland);blocks.set(4,10,12,B::Rose);
    blocks.set(6,9,12,B::Tamped_Path);blocks.set(6,10,12,B::Wheat_Crop_3);
    blocks.set(1,0,20,B::Carrot_Crop_3);blocks.set(3,0,20,B::Carrot_Crop_3);
    auto neighbor=[](int x,int y,int z){return x==1&&y==-1&&z==20?B::Farmland_Wet:B::Air;};
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,neighbor,{},[](int,int,int){return uint8_t(0);},false,1));
    m->geometry_version=42;std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};chunks[0].section_visible.fill(true);
    const glm::vec3 camera{17.f,17.f,26.f};auto view=glm::lookAt(camera,glm::vec3(13.f,10.f,8.f),glm::vec3(0,1,0));auto projection=glm::ortho(-14.f,14.f,-9.f,9.f,.1f,100.f);
    glViewport(0,0,W,H);std::vector<glm::uvec4> flora,edge,shaped;
    for(int i=0;i<12;++i){r.clear_screen(.16f,.18f,.21f);r.render_chunks(chunks,0,view,projection,1.f,false,{},camera,glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);glFinish();
        if(r.debug_gpu_section_quads({0,0,0},1,flora,2)&&r.debug_gpu_section_quads({0,0,0},0,edge,2)&&r.debug_gpu_section_quads({0,0,0},1,shaped,1)&&!flora.empty()&&!edge.empty()&&!shaped.empty())break;
    }
    const auto check=[&](const auto& records,int x,int y,int z,bool root){std::set<unsigned> faces;for(auto q:records)if(int(q.x&31u)==x&&int((q.x>>5u)&31u)==y&&int((q.x>>10u)&31u)==z){
        if(bool(q.z&4u)!=root)std::cerr<<"Root mismatch "<<x<<","<<y<<","<<z<<" expected "<<root<<" tag "<<q.z<<std::endl;assert(bool(q.z&4u)==root);faces.insert((q.x>>15u)&7u);}assert((faces==std::set<unsigned>{6,7}));};
    for(unsigned i=0;i<crops.size();++i)check(flora,2+2*(i%12),10,3+4*(i/12),true);
    for(int x:{2,4,6})check(flora,x,10,12,false);
    check(edge,1,0,20,true);check(edge,3,0,20,false);
    for(unsigned i=0;i<crops.size();++i){bool top=false;for(auto q:shaped)if((q.x&31u)==2+2*(i%12)&&((q.x>>5u)&31u)==9&&((q.x>>10u)&31u)==3+4*(i/12)&&((q.x>>15u)&7u)==2u){
        assert((q.w&127u)==60u);top=true;}assert(top);}
    std::vector<unsigned char> pixels(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream out(argv[1],std::ios::binary);out<<"P6\n"<<W<<' '<<H<<"\n255\n";for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<char*>(pixels.data()+y*W*3),W*3);
    std::cout<<"PASS GL 24 crop root pairs, three controls, cross-section root and missing-neighbor control, 24 exact 15/16 soil tops\n";
    }
    glfwDestroyWindow(win);glfwTerminate();
}
