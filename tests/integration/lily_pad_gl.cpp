#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Lily_Pad.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <set>
int main(int argc,char**argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1000,H=720;
    auto* win=glfwCreateWindow(W,H,"OptiCraft source lily",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    {
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;using B=Block_Types;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    blocks.set(8,10,8,Lily_Pad::block);blocks.set(9,10,8,B::Water);blocks.set(20,10,20,Lily_Pad::block);
    // A small pond for actual visual inspection in addition to isolated geometry.
    for(int z=12;z<18;++z)for(int x=8;x<14;++x){
        blocks.set(x,9,z,B::Stone);blocks.set(x,10,z,((x+z)%3==0)?Lily_Pad::block:B::Water);
    }
    const auto neighbor=[](int,int,int){return B::Air;};
    const auto neighborMeta=[](int,int,int)->uint8_t{return 0;};
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,neighbor,{},neighborMeta,false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};chunks[0].section_visible.fill(true);
    const glm::vec3 camera{23.f,24.f,29.f};auto view=glm::lookAt(camera,glm::vec3(13,10,14),glm::vec3(0,1,0));
    auto projection=glm::ortho(-10.f,10.f,-7.2f,7.2f,.1f,100.f);
    glViewport(0,0,W,H);
    std::vector<glm::uvec4> shaped,water;
    for(int i=0;i<10;++i){
        r.clear_screen(.16f,.18f,.21f);r.render_chunks(chunks,0,view,projection,1.f,false,{},camera,glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);glFinish();
        if(r.debug_gpu_section_quads({0,0,0},1,shaped,1)&&r.debug_gpu_section_quads({0,0,0},1,water,3)&&!shaped.empty()&&!water.empty())break;
    }
    assert(!shaped.empty()&&!water.empty());
    const uint32_t lo=4u|(56u<<7u)|(4u<<14u)|(60u<<21u),hi=58u|(60u<<7u);
    for(auto [x,z]:{std::pair{8u,8u},std::pair{20u,20u}}){
        std::set<unsigned> leaf,fluid;
        for(auto q:shaped)if((q.x&31u)==x&&((q.x>>5)&31u)==10&&((q.x>>10)&31u)==z){assert(q.z==lo&&q.w==hi);leaf.insert((q.x>>15)&7);}
        for(auto q:water)if((q.x&31u)==x&&((q.x>>5)&31u)==10&&((q.x>>10)&31u)==z){
            const auto f=(q.x>>15)&7;fluid.insert(f);if(f==2)assert(q.w==0xdfffdfffu);
        }
        assert((leaf==std::set<unsigned>{0,1,2,3,4,5}));
        if(x==20)assert((fluid==std::set<unsigned>{0,1,2,3,4,5}));
        else assert(!fluid.contains(0)&&fluid.contains(2));
    }
    std::vector<unsigned char> pixels(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream image(argv[1],std::ios::binary);image<<"P6\n"<<W<<' '<<H<<"\n255\n";for(int y=H-1;y>=0;--y)image.write(reinterpret_cast<char*>(pixels.data()+y*W*3),W*3);
    std::cout<<"PASS GL actual 6 leaf faces per source, independent water and precise free waterline.\n";
    }
    glfwDestroyWindow(win);glfwTerminate();
}
