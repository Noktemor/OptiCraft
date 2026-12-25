#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Flower_Pot.h"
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
    auto* win=glfwCreateWindow(W,H,"OptiCraft flower pots",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    {
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;using B=Block_Types;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    for(unsigned m=0;m<=Flower_Pot::plants.size();++m){
        const int x=4+3*(m%7),z=4+3*(m/7);
        blocks.set(x,9,z,B::Stone);blocks.set(x,10,z,Flower_Pot::block);blocks.set_meta(x,10,z,uint8_t(m));
        if(m&&Flower_Pot::decode(m)!=B::Cactus)blocks.set(x,2,z,Flower_Pot::decode(m));
    }
    const auto neighbor=[](int,int,int){return B::Air;};
    const auto neighborMeta=[](int,int,int)->uint8_t{return 0;};
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,neighbor,{},neighborMeta,false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};chunks[0].section_visible.fill(true);
    const glm::vec3 camera{23.f,27.f,37.f};auto view=glm::lookAt(camera,glm::vec3(13,10,10),glm::vec3(0,1,0));
    auto projection=glm::ortho(-13.f,13.f,-9.36f,9.36f,.1f,100.f);
    glViewport(0,0,W,H);
    std::vector<glm::uvec4> shaped,refs;
    for(int i=0;i<10;++i){
        r.clear_screen(.16f,.18f,.21f);r.render_chunks(chunks,0,view,projection,1.f,false,{},camera,glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);glFinish();
        if(r.debug_gpu_section_quads({0,0,0},1,shaped,1)&&r.debug_gpu_section_quads({0,0,0},0,refs,2)&&!shaped.empty()&&!refs.empty())break;
    }
    assert(!shaped.empty()&&!refs.empty());
    unsigned sprite=0,box=0;
    const uint32_t lo=24u|(12u<<7u)|(24u<<14u)|(40u<<21u),hi=44u|(40u<<7u);
    for(unsigned k=0;k<=Flower_Pot::plants.size();++k){
        const unsigned x=4+3*(k%7),z=4+3*(k/7);
        std::set<unsigned> faces,atlas;
        for(auto q:shaped)if((q.x&31u)==x&&((q.x>>5)&31u)==10&&((q.x>>10)&31u)==z){
            const unsigned f=(q.x>>15)&7;
            if(f>=6){faces.insert(f);atlas.insert(q.y&0x7fffu);++sprite;}
            if(q.z==lo&&q.w==hi){assert(k==Flower_Pot::encode(B::Cactus)&&f<6);faces.insert(f);++box;}
        }
        if(k==0)assert(faces.empty());
        else if(Flower_Pot::decode(k)==B::Cactus)assert((faces==std::set<unsigned>{0,1,2,3,4,5}));
        else{
            assert((faces==std::set<unsigned>{6,7}));
            std::set<unsigned> original;
            for(auto q:refs)if((q.x&31u)==x&&((q.x>>5)&31u)==2&&((q.x>>10)&31u)==z)original.insert(q.y&0x7fffu);
            assert(!original.empty()&&original==atlas);
        }
    }
    assert(sprite==66&&box==6);
    // Retain a static actual renderer screenshot only.
    std::vector<unsigned char> pixels(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream image(argv[1],std::ios::binary);image<<"P6\n"<<W<<' '<<H<<"\n255\n";for(int y=H-1;y>=0;--y)image.write(reinterpret_cast<char*>(pixels.data()+y*W*3),W*3);
    std::cout<<"PASS GL: 66 exact reference texture sprites, 6 real cactus box faces, empty pot no plant.\n";
    }
    glfwDestroyWindow(win);glfwTerminate();
}
