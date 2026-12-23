// OpenGL pixel-regression scene. Link with game objects in place of main.cpp.
// Run from a game assets directory with a GL 4.3 display; argument: PPM prefix.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"

int main(int argc,char** argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=990,H=540;
    auto* window=glfwCreateWindow(W,H,"OptiCraft water glint regression",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);
    r.set_gpu_sync_residency(true);r.set_chunk_fade_seconds(0.f);
    using B=Block_Types;
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){
        // Left test basin receives zero sky light; at right, lava has the
        // same shape as the middle lake but a different atlas material.
        for(int y=0;y<32;++y)light.set_sky(x,y,z,x<8?0:15);
        if(z<2){blocks.set(x,8,z,B::Grass);blocks.set(x,7,z,B::Dirt); continue;}
        blocks.set(x,6,z,B::Sand);
        if(x==7||x==23||x==31){
            blocks.set(x,8,z,B::Cobblestone);blocks.set(x,7,z,B::Stone);
        }else{
            blocks.set(x,7,z,x>=24?B::Lava:B::Water);
            if(x>=24)light.set_block(x,8,z,12);
        }
    }
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,{},{},{},false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};
    chunks[0].section_visible.fill(true);
    const glm::vec3 eye{15.5f,11.3f,29.8f},front=glm::normalize(glm::vec3(15.5f,8.0f,13.8f)-eye);
    const glm::vec3 right=glm::normalize(glm::cross(front,glm::vec3(0,1,0))),up=glm::cross(right,front);
    const auto view=glm::lookAt(eye,eye+front,up);
    const auto projection=glm::perspective(glm::radians(62.f),float(W)/H,.05f,130.f);
    glViewport(0,0,W,H);
    for(int mode=0;mode<4;++mode){
        const glm::vec3 sun=mode==2?glm::normalize(glm::vec3(0,-.6f,-.8f)):
            glm::normalize(glm::vec3(0,.22f,mode==3?1.f:-1.f));
        const glm::vec3 base=mode==2?glm::vec3(.05f,.07f,.16f):glm::vec3(.49f,.56f,.76f);
        double sampleTime=mode==1?11.25:10.0;
        for(int i=0;i<3;++i){
            glfwSetTime(mode==0&&i==0?1.0:sampleTime);
            r.clear_screen(base.r,base.g,base.b);
            r.draw_sky(eye,right,up,view,projection,sun,-sun,.7f,0.f,0.f,float(sampleTime),mode==2?0.f:1.f,.18f);
            r.render_chunks(chunks,0,view,projection,mode==2?.16f:.84f,false,{},eye,base,sun,false);
            glFinish();
        }
        std::vector<glm::uvec4> quads;
        assert(r.debug_gpu_section_quads({0,0,0},0,quads,3)&&quads.size()>400);
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string(argv[1])+std::to_string(mode)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS OpenGL scenes: two ripple phases, night and looking away; open water, dark water and lava.\n";
}
