#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Glass_Panes.h"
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
    auto* win=glfwCreateWindow(W,H,"OptiCraft connected panes",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    {
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;using B=Block_Types;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    using namespace Glass_Panes;
    for(int y:{10,11}){
        for(int x=4;x<=6;++x)blocks.set(x,y,8,pane_for(unsigned(x+y)%colors));
        blocks.set(3,y,8,B::Stone);blocks.set(7,y,8,glass_for(14));
    }
    blocks.set(10,10,15,clear_pane);blocks.set(11,10,15,glass_for(11));
    const auto neighbor=[](int,int,int){return B::Air;};
    const auto neighborMeta=[](int,int,int)->uint8_t{return 0;};
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,neighbor,{},neighborMeta,false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};chunks[0].section_visible.fill(true);
    const glm::vec3 camera{23.f,24.f,29.f};auto view=glm::lookAt(camera,glm::vec3(13,10,14),glm::vec3(0,1,0));
    auto projection=glm::ortho(-10.f,10.f,-7.2f,7.2f,.1f,100.f);
    glViewport(0,0,W,H);
    std::vector<glm::uvec4> shaped;
    for(int i=0;i<10;++i){
        r.clear_screen(.16f,.18f,.21f);r.render_chunks(chunks,0,view,projection,1.f,false,{},camera,glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);glFinish();
        if(r.debug_gpu_section_quads({0,0,0},1,shaped,1)&&!shaped.empty())break;
    }
    std::cout<<"GL shaped count "<<shaped.size()<<std::endl;assert(shaped.size()==63);
    for(unsigned x=4;x<=6;++x)for(unsigned y:{10u,11u}){
        std::array<unsigned,6> counts{};unsigned lo=64,hi=0;
        for(auto q:shaped)if((q.x&31u)==x&&((q.x>>5)&31u)==y&&((q.x>>10)&31u)==8u){
            assert(q.y&0x20000u);const auto f=(q.x>>15)&7;assert(f<6);++counts[f];
            if(f==4||f==5){lo=std::min(lo,q.z&127u);hi=std::max(hi,(q.z>>21u)&127u);}
        }
        assert(counts[0]==0&&counts[1]==0&&counts[4]==3&&counts[5]==3&&counts[y==10?3:2]==3&&counts[y==10?2:3]==0);
        assert(lo==0&&hi==64); // one voxel-wide UV frame in the vertex shader
    }
    std::array<unsigned,6> counts{};
    for(auto q:shaped)if((q.x&31u)==10&&((q.x>>5)&31u)==10&&((q.x>>10)&31u)==15){assert(q.y&0x20000u);++counts[(q.x>>15)&7];}
    assert(counts[0]==0&&counts[1]==1&&counts[2]==2&&counts[3]==2&&counts[4]==2&&counts[5]==2);
    std::vector<unsigned char> pixels(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream image(argv[1],std::ios::binary);image<<"P6\n"<<W<<' '<<H<<"\n255\n";for(int y=H-1;y>=0;--y)image.write(reinterpret_cast<char*>(pixels.data()+y*W*3),W*3);
    std::cout<<"PASS actual GL 63 pane faces, voxel UV flag, no duplicate horizontal/vertical caps, glass connection.\n";
    }
    glfwDestroyWindow(win);glfwTerminate();
}
