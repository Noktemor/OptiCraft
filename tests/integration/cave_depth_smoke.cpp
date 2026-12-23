// Matched OpenGL cavern depth frames, or save the same cave for live game smoke.
// Link with the game objects in place of main.cpp. Run from the source root.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"

using B=Block_Types;
constexpr std::array<glm::ivec3,4> lamps{
    glm::ivec3(11,7,25),glm::ivec3(18,7,17),glm::ivec3(12,7,8),glm::ivec3(21,9,6)
};
void make_cavern(Chunk_Block_Grid& blocks,bool light){
    blocks.fill(B::Stone);
    for(int z=3;z<31;++z)for(int x=3;x<29;++x){
        const int dx=std::abs(x-15);
        const int ceiling=16-dx/4+((x*3+z*5)%4==1?1:0)+(z<16?1:0);
        const int floor=6+(x<7||x>25);
        for(int y=floor+1;y<ceiling;++y){
            const bool enteringAlcove=(x<8&&z<16)||(x>24&&z>22);
            const int inward=(z==19||z==20)?12:(z==11||z==12)?13:0;
            const bool ridge=((x<inward&&x>5)||(x>29-inward&&x<24))&&y>=10+(x%3);
            if(!enteringAlcove&&!ridge) blocks.set(x,y,z,B::Air);
        }
        if((x*11+z*3)%16<4)blocks.set(x,floor,z,B::Gravel);
        if((x*7+z*13)%21==4)blocks.set(x,ceiling,z,B::Cobblestone);
    }
    for(int y=7;y<12;++y){
        for(int z=8;z<26;++z){
            if((y*7+z*3)%7==1)blocks.set(8,y,z,B::Copper_Ore);
            if((y*7+z*5)%11==1)blocks.set(24,y,z,B::Iron_Ore);
        }
    }
    for(int x=11;x<=21;++x)if(x%3==0)blocks.set(x,7,4,B::Cobblestone);
    for(int y=7;y<=8;++y)for(int x=20;x<=22;++x)for(int z=5;z<=7;++z)
        blocks.set(x,y,z,B::Mossy_Stone);
    if(light)for(const auto& p:lamps)blocks.set(p.x,p.y,p.z,B::Torch);
}

int main(int argc,char** argv){
    assert((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const bool close=argc==3&&std::string(argv[1])=="close";
    if(argc==3&&!close){
        assert(std::string(argv[1])=="save");
        const std::filesystem::path dest(argv[2]);
        std::filesystem::create_directories(dest);
        const World_File file(dest/"world.json");
        World_Settings st;st.name="Cave depth comparison";st.seed=31337;st.generation_algorithm=6;
        st.dimension="overworld";st.game_mode="spectator";st.has_player_position=true;
        st.player_x=15.5f;st.player_y=7.0f;st.player_z=29.0f;
        assert(file.save(st));
        Chunk_Block_Grid blocks;make_cavern(blocks,true);
        assert(file.save_chunk(0,0,0,"Classic",blocks)&&file.flush_chunks("Classic"));
        std::cout<<"PASS written a closed cave with four ordinary torches.\n";return 0;
    }
    assert(glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1056,H=600;
    auto* window=glfwCreateWindow(W,H,"OptiCraft cave depth",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().upload_to_opengl());
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);
    r.set_gpu_sync_residency(true);r.set_chunk_fade_seconds(0.f);
    const auto eye=close?glm::vec3(13.3f,8.75f,23.4f):glm::vec3(15.5f,8.75f,29.0f);
    const auto aim=close?glm::vec3(11.2f,7.2f,16.8f):glm::vec3(15.5f,9.1f,8.0f);
    const auto view=glm::lookAt(eye,aim,glm::vec3(0,1,0));
    const auto projection=glm::perspective(glm::radians(67.f),float(W)/H,.05f,100.f);
    glViewport(0,0,W,H);
    for(int mode=0;mode<3;++mode){
        Chunk_Block_Grid blocks;make_cavern(blocks,mode!=1);
        Chunk_Light_Grid light;
        // Same test skylight and block levels are sent to old and new shaders.
        // The live check uses the actual lighting system and the same cave.
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            int level=0;
            if(mode!=1)for(const auto& p:lamps){
                level=std::max(level,14-std::abs(x-p.x)-std::abs(y-p.y)-std::abs(z-p.z));
            }
            light.set_block(x,y,z,level);
            light.set_sky(x,y,z,mode==2?15:0);
        }
        auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,{},{},{},false,1));
        m->geometry_version=42+mode;
        std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42u+unsigned(mode)}};
        chunks[0].section_visible.fill(true);
        for(int k=0;k<4;++k){
            glfwSetTime(k==0?20.0*mode+1.0:20.0*mode+10.0);
            r.clear_screen(.035f,.040f,.05f);
            r.render_chunks(chunks,0,view,projection,mode==2?.96f:.85f,false,{},eye,{}, glm::normalize(glm::vec3(.6f,.4f,.1f)),false);
            glFinish();
        }
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string{argv[close?2:1]}+std::to_string(mode)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS rendered the lit, zero-light and full-skylight scenes.\n";
}
