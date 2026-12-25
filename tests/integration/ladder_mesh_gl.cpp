#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Ladder_Mount.h"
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
    auto* win=glfwCreateWindow(W,H,"OptiCraft ladder cutout",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    {
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;using B=Block_Types;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    constexpr B ladder=B(411);
    for(uint8_t f=0;f<4;++f){
        const glm::ivec3 p(4+6*f,10,5),q(4+6*f,10,15);
        for(const auto c:{p,q}){blocks.set(c.x,c.y,c.z,ladder);blocks.set_meta(c.x,c.y,c.z,f);}
        const auto wall=q+Ladder_Mount::offset(f);blocks.set(wall.x,wall.y,wall.z,B::Stone);
    }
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
    std::cout<<"GL shaped count "<<shaped.size()<<std::endl;assert(shaped.size()==12);
    constexpr unsigned outward[]{4,1,5,0};
    for(unsigned f=0;f<4;++f)for(unsigned z:{5u,15u}){
        std::set<unsigned> faces;
        for(auto q:shaped)if((q.x&31u)==4+6*f&&((q.x>>5)&31u)==10&&((q.x>>10)&31u)==z)
            faces.insert((q.x>>15)&7);
        if(z==15)assert((faces==std::set<unsigned>{outward[f]}));
        else assert((faces==std::set<unsigned>{outward[f],outward[f]^1u}));
    }
    std::vector<unsigned char> pixels(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream image(argv[1],std::ios::binary);image<<"P6\n"<<W<<' '<<H<<"\n255\n";for(int y=H-1;y>=0;--y)image.write(reinterpret_cast<char*>(pixels.data()+y*W*3),W*3);
    std::cout<<"PASS actual GL 12 ladder broad faces: all four facings, four wall faces culled, no thin edge faces.\n";
    }
    glfwDestroyWindow(win);glfwTerminate();
}
