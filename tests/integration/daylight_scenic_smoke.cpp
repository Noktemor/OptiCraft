// Actual OpenGL screenshot fixture, linked with the game instead of main.cpp.
// Run from the repository root with an active display; argument: output prefix.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"

int main(int argc,char** argv){
    const bool exportWorld=argc==3&&std::string(argv[1])=="--world";
    assert(argc==2||exportWorld);
    constexpr int W=1024,H=580;
    if(!exportWorld){
        assert(glfwInit());
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        auto* window=glfwCreateWindow(W,H,"OptiCraft daylight comparison",nullptr,nullptr);assert(window);
        glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    }
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",!exportWorld)>0);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;
    using B=Block_Types;
    constexpr int lake=7;
    int surface[32][32]{};
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        float lakeRatio=std::hypot((x-15.0f)/11.0f,(z-15.0f)/10.0f);
        float ridge=std::max(0.0f,9.5f-std::hypot(float(x)-5.0f,(float(z)-1.0f)*1.34f))+
                    std::max(0.0f,12.2f-std::hypot(float(x)-28.0f,(float(z)-4.0f)*1.50f));
        int h=std::clamp(int(4.7f+4.1f*std::min(std::max(lakeRatio-.75f,0.f),.98f)+ridge+
            .73f*std::sin(float(x)*.55f)*std::cos(float(z)*.47f)),4,23);
        surface[x][z]=h;
        for(int y=0;y<=h;++y){
            if(h<=lake&&y>=h-1)blocks.set(x,y,z,B::Sand);
            else if(y==h) blocks.set(x,y,z,h>=13&&(x+z)%5<3?B::Stone:B::Grass);
            else blocks.set(x,y,z,y>h-3?B::Dirt:B::Stone);
        }
        for(int y=h+1;y<=lake;++y)blocks.set(x,y,z,B::Water);
    }
    for(auto point:{glm::ivec2{6,10},{9,6},{4,16},{3,22},{11,4},{21,3},{25,9},{28,14},{28,21},{25,25}}){
        int x=point.x,z=point.y,h=surface[x][z];
        if(h<=lake)continue;
        int trunk=((x+z)%3)+4;
        for(int y=1;y<=trunk;++y)blocks.set(x,h+y,z,B::Oak_Log);
        for(int k=-2;k<=1;++k)for(int dx=-2;dx<=2;++dx)for(int dz=-2;dz<=2;++dz){
            if(k==1&&std::abs(dx)+std::abs(dz)>1)continue;
            if(std::abs(dx)+std::abs(dz)>3||(!dx&&!dz&&k<=0))continue;
            blocks.set(x+dx,h+trunk+k,z+dz,B::Oak_Leaf);
        }
    }
    for(int x=1;x<31;++x)for(int z=1;z<31;++z){
        int h=surface[x][z];
        if(h>lake && blocks.get(x,h,z)==B::Grass && blocks.get(x,h+1,z)==B::Air &&
           (x*31+z*17+x*z)%9==1)blocks.set(x,h+1,z,(x+z)%5==0?B::Dandelion:B::Tall_Grass);
    }
    if(exportWorld){
        const auto root=std::filesystem::path(argv[2]);
        assert(!std::filesystem::exists(root)&&std::filesystem::create_directories(root));
        World_File file(root/"world.json");
        World_Settings settings;settings.name="Scenic palette";settings.seed=31337;settings.generation_algorithm=9;settings.hydrology_revision=2;
        settings.game_mode="creative";settings.difficulty=-1;settings.has_player_position=true;
        settings.player_x=17.5f;settings.player_y=718.0f;settings.player_z=34.5f;
        assert(file.save(settings));
        World_Generator gen("Classic",settings.seed,Dimension_Id::Overworld);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);
        const auto key=gen.get_storage_key();
        for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
            if(cx==0&&cz==0){assert(file.save_chunk(cx,22,cz,key,blocks));continue;}
            Chunk_Block_Grid other;
            for(int x=0;x<32;++x)for(int z=0;z<32;++z){
                const int wx=cx*32+x,wz=cz*32+z;
                const int h=5+int(1.25f*std::sin(wx*.13f)*std::cos(wz*.18f));
                for(int y=0;y<=h;++y)other.set(x,y,z,y==h?B::Grass:y>h-2?B::Dirt:B::Stone);
            }
            if(cx==0&&cz==1){
                // Fixed terrace under the camera; the pond and trees lie north.
                for(int x=13;x<=22;++x)for(int z=2;z<=6;++z)for(int y=6;y<=13;++y)
                    other.set(x,y,z,y==13?B::Grass:B::Stone);
            }
            assert(file.save_chunk(cx,22,cz,key,other));
        }
        assert(file.flush_chunks(key));
        std::cout<<"PASS exported deterministic scenic world.\n";return 0;
    }
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){
        unsigned sky=15;
        for(int y=31;y>=0;--y){
            B b=blocks.get(x,y,z);
            if(get_block_props(b).is_solid&&b!=B::Oak_Leaf)sky=0;
            if(b==B::Oak_Leaf)sky=std::min(sky,11u);
            light.set_sky(x,y,z,sky);
        }
    }
    const auto lookup=[&](int x,int y,int z)->B {
        if(y<0)return B::Stone;
        if(y==0)return B::Stone;
        (void)x;(void)z;return B::Air;
    };
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,lookup,
                   [](int,int y,int)->uint8_t{return y<1?0:0xf0;},{},false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};
    chunks[0].section_visible.fill(true);
    const glm::vec3 eye{17.5f,16.2f,34.5f},front=glm::normalize(glm::vec3(15.f,13.6f,9.f)-eye);
    const glm::vec3 right=glm::normalize(glm::cross(front,glm::vec3(0,1,0))),up=glm::cross(right,front);
    const auto view=glm::lookAt(eye,eye+front,up);
    const auto projection=glm::perspective(glm::radians(53.f),float(W)/H,.05f,130.f);
    glViewport(0,0,W,H);
    r.set_chunk_fade_seconds(0.f);
    glfwSetTime(1.0);
    for(int hour=0;hour<3;++hour){
        const glm::vec3 sun=hour==0?glm::normalize(glm::vec3(-.42f,.92f,-.29f)):
            hour==1?glm::normalize(glm::vec3(-.78f,.18f,-.59f)):glm::normalize(glm::vec3(-.42f,-.83f,-.22f));
        const glm::vec3 base=hour==0?glm::vec3(.55f,.75f,.95f):hour==1?glm::vec3(.47f,.52f,.72f):glm::vec3(.05f,.07f,.16f);
        const float lighting=hour==0?.99f:hour==1?.83f:.14f;
        for(int i=0;i<3;++i){
            glfwSetTime(hour==0&&i==0?1.0:10.0);
            r.clear_screen(base.r,base.g,base.b);
            r.draw_sky(eye,right,up,view,projection,sun,-sun,.7f,0.f,0.f,6.f,hour==2?0.f:1.f,.18f);
            r.render_chunks(chunks,0,view,projection,lighting,false,{},eye,base,sun,false);
            glFinish();
        }
        std::vector<glm::uvec4> quads;
        assert(r.debug_gpu_section_quads({0,0,0},0,quads)&&!quads.empty());
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string(argv[1])+std::to_string(hour)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS OpenGL daylight, low sun, and night scene rendered.\n";
}
