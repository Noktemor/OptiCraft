// Matched real OpenGL frames, or save the same three-chunk cavern for Vulkan.
// Link against the game objects in place of main.cpp; run from the game root.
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
#include <vector>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"

using B=Block_Types;
constexpr int first_chunk=-2, last_chunk=0;
constexpr std::array<glm::ivec3,9> lamps{
    glm::ivec3(11,7,24), glm::ivec3(22,7,10), glm::ivec3(10,9,-2),
    glm::ivec3(20,7,-12), glm::ivec3(11,9,-23), glm::ivec3(21,7,-32),
    glm::ivec3(9,8,-42), glm::ivec3(16,7,-44), glm::ivec3(23,9,-43)
};
static B terrain(int x,int y,int z,bool lit){
    if(x<1||x>30||y<0||y>=32||z<-47||z>30)return B::Stone;
    const int side=std::abs(x-16);
    int floor=6+(side>11);
    const std::array<glm::ivec2,4> ledges{{{10,-2},{11,-23},{23,-43},{9,-42}}};
    for(const auto p:ledges)if(std::abs(p.x-x)<2&&std::abs(p.y-z)<2)floor=p.x==9?7:8;
    const int inner=side+std::abs((z+64)%19-9)/3;
    const int roof=20-inner/4+((x*5+(z+64)*3)%7==1?1:0);
    const bool ridge=((z+62)%18<2)&&y>10+std::max(0,7-inner/2)&&side>4;
    if(y>floor&&y<roof&&!ridge){
        if(lit)for(const auto p:lamps)if(p.x==x&&p.y==y&&p.z==z)return B::Torch;
        return B::Air;
    }
    const int n=(x*79+y*17+(z+64)*13+x*y)%53;
    if(y>floor&&n<3)return B::Copper_Ore;
    if(n<8)return y<9?B::Gravel:B::Cobblestone;
    if(y==floor&&side>7&&n<16)return B::Mossy_Stone;
    return B::Stone;
}
static int illumination(int x,int y,int z,int mode){
    int level=0;
    if(mode!=1)for(const auto p:lamps)
        level=std::max(level,14-std::abs(x-p.x)-std::abs(y-p.y)-std::abs(z-p.z));
    return level;
}
int main(int argc,char** argv){
    assert((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    constexpr glm::vec3 eye{15.5f,9.0f,29.0f};
    if(argc==3){
        assert(std::string(argv[1])=="save");
        const std::filesystem::path dest(argv[2]);
        std::filesystem::create_directories(dest);
        World_File file(dest/"world.json");
        World_Settings st;st.name="The deep gallery";st.seed=31337;st.generation_algorithm=6;
        st.dimension="overworld";st.game_mode="spectator";st.has_player_position=true;
        st.player_x=eye.x;st.player_y=7.2f;st.player_z=eye.z;
        assert(file.save(st));
        for(int cz=first_chunk;cz<=last_chunk;++cz){
            Chunk_Block_Grid blocks;
            for(int y=0;y<32;++y)for(int x=0;x<32;++x)for(int z=0;z<32;++z)
                blocks.set(x,y,z,terrain(x,y,z+32*cz,true));
            assert(file.save_chunk(0,0,cz,"Classic",blocks));
        }
        assert(file.flush_chunks("Classic"));
        std::cout<<"PASS saved a cavern about 76 blocks from camera to far wall.\n";return 0;
    }
    assert(glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1152,H=640;
    auto* w=glfwCreateWindow(W,H,"OptiCraft distant cave",nullptr,nullptr);assert(w);
    glfwMakeContextCurrent(w);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().upload_to_opengl());
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);
    r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);r.set_chunk_fade_seconds(0.f);
    const auto view=glm::lookAt(eye,glm::vec3(16.1f,8.45f,-30.f),glm::vec3(0,1,0));
    const auto projection=glm::perspective(glm::radians(62.f),float(W)/H,.05f,180.f);
    glViewport(0,0,W,H);
    for(int mode=0;mode<3;++mode){
        std::vector<Renderable_Chunk> chunks;
        for(int cz=first_chunk;cz<=last_chunk;++cz){
            Chunk_Block_Grid blocks;Chunk_Light_Grid light;
            const bool lit=mode!=1;const unsigned sky=mode==2?15:0;
            for(int y=0;y<32;++y)for(int x=0;x<32;++x)for(int z=0;z<32;++z){
                blocks.set(x,y,z,terrain(x,y,z+32*cz,lit));
                light.set_block(x,y,z,illumination(x,y,z+32*cz,mode));
                light.set_sky(x,y,z,sky);
            }
            auto mesh=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,cz,
                [=](int x,int y,int z){return terrain(x,y,z,lit);},
                [=](int x,int y,int z){return uint8_t((sky<<4)|illumination(x,y,z,mode));},{},false,1));
            mesh->geometry_version=110+mode;
            chunks.push_back({{0,0,cz},mesh,110u+unsigned(mode)});
            chunks.back().section_visible.fill(true);
        }
        for(int k=0;k<5;++k){
            glfwSetTime(k==0?20.*mode+1.:20.*mode+10.);
            r.clear_screen(.035f,.04f,.05f);
            r.render_chunks(chunks,0,view,projection,mode==2?.96f:.85f,false,{},eye,{},glm::normalize(glm::vec3(.6f,.4f,.1f)),false);
            glFinish();
        }
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string(argv[1])+std::to_string(mode)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS OpenGL distance, sky and no-light frames.\n";
}
