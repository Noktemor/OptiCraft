#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <tuple>
// OpenGL integration smoke. Link against the game objects in place of main.cpp;
// run from the OptiCraft directory with a GL 4.3 context (e.g. Xvfb/llvmpipe).
// The argument is the destination for the rendered PPM.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/fluids/Waterlogged.h"
#include "world/blocks/Block_Shapes.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cassert>
#include <fstream>
#include <filesystem>
#include <iostream>
int main(int argc,char**argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=820,H=400;
    auto* win=glfwCreateWindow(W,H,"OptiCraft liquid sections",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    Renderer r;assert(r.initialize());r.set_gpu_compatibility_mode(true);r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    Chunk_Block_Grid blocks;Chunk_Light_Grid light;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)light.set_sky(x,y,z,15);
    using B=Block_Types;
    auto liquid=[&](int x,int y,int z,uint8_t meta,B id=B::Water){blocks.set(x,y,z,id);blocks.set_meta(x,y,z,meta);};
    auto stone=[&](int x,int y,int z){blocks.set(x,y,z,B::Stone);};
    // The main shaft must not inherit the weak lateral flow's height.
    for(int y=10;y<=13;++y)liquid(12,y,14,y==13?0:8);
    for(int y=10;y<=12;++y)liquid(13,y,14,5);
    // An isolated upper flow spills sideways onto a lower, shallow shelf.
    liquid(17,11,14,1);stone(17,10,14);
    liquid(18,10,14,5);stone(18,9,14);
    // A genuine free surface still slopes; an isolated source stays flat.
    liquid(20,10,14,0);liquid(21,10,14,5);
    liquid(24,10,14,0);
    // Lava uses the same geometry, but retains its separate material.
    liquid(26,11,14,0,B::Lava); liquid(26,10,14,8,B::Lava); liquid(27,10,14,6,B::Lava);
    // Test the far top corner, where "above" can lie across X, Y and Z
    // simultaneously. The lower diagonal water sample has water above it.
    liquid(31,31,31,4);
    const auto logged=[&](int x,int y,int z,B id,uint8_t meta=0){
        blocks.set(x,y,z,id);blocks.set_meta(x,y,z,uint8_t(Waterlogged::bit|meta));
    };
    logged(5,12,31,B::Oak_Slab);
    logged(6,12,31,B::Oak_Stairs,2);
    logged(7,12,31,B::Nether_Brick_Fence);
    logged(8,12,31,B::Nether_Brick_Fence);
    liquid(5,12,30,5);liquid(6,12,30,4);liquid(7,12,30,1);
    logged(31,12,14,B::Oak_Slab,8);
    logged(31,12,15,B::Oak_Stairs,5);
    logged(31,12,16,B::Nether_Brick_Fence);
    liquid(30,12,14,0);liquid(30,12,15,3);

    const auto neighbor=[](int x,int y,int z) {
        if(x==32&&z==32&&(y==31||y==32))return B::Water;
        if(y==12&&z==32&&x>=5&&x<=8)return B::Water;
        if(y==12&&x==32&&z>=14&&z<=16)return B::Water;
        return B::Air;
    };
    const auto neighborMeta=[](int,int,int)->uint8_t {return 4;};
    auto m=std::make_shared<Chunk_Meshes>(prepare_chunk_gpu_input(blocks,light,{}, {},0,0,0,neighbor,{},neighborMeta,false,1));
    m->geometry_version=42;
    std::vector<Renderable_Chunk> chunks{{{0,0,0},m,42}};
    chunks[0].section_visible.fill(true);
    std::vector<glm::uvec4> quads;
    const glm::vec3 camera{19.0f,14.0f,26.f};
    auto view=glm::lookAt(camera,glm::vec3(19.f,11.f,14.5f),glm::vec3(0,1,0));
    auto projection=glm::ortho(-8.4f,8.4f,-4.1f,4.1f,.1f,64.f);
    glViewport(0,0,W,H);
    for(int i=0;i<6;++i){
       r.clear_screen(.16f,.18f,.21f);
       r.render_chunks(chunks,0,view,projection,1.f,false,{},camera,glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);
       glFinish();
       if(r.debug_gpu_section_quads({0,0,0},1,quads,3)&&!quads.empty())break;
    }
    assert(!quads.empty());
    auto face=[&](unsigned x,unsigned y,unsigned f,unsigned z=14){
        for(auto q:quads)if((q.x&31u)==x&&((q.x>>5u)&31u)==y&&((q.x>>10u)&31u)==z&&((q.x>>15u)&7u)==f)return q;
        std::cerr<<"Missing face "<<x<<"/"<<y<<"/"<<f<<std::endl;std::abort();
    };
    unsigned errors=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;errors+=!ok;};
    for(unsigned y=10;y<=12;++y){
        check(face(12,y,4).w==0xffffffffu,"waterfall front touches block above");
        check((face(12,y,4).x&(1u<<27u))!=0u,"falling water carries the animation tag");
        check((face(13,y,4).x&(1u<<27u))==0u,"lateral flow has no falling-water tag");
    }
    check((face(12,13,4).x&(1u<<27u))==0u,"source lip keeps ordinary material");
    auto ledge=face(17,11,0),lower=face(18,10,2);
    check((ledge.x&(1u<<26u))!=0u&&ledge.z==((lower.z&65535u)|((lower.w&65535u)<<16u)),"spill skirt lands exactly on lower edge");
    auto source=face(20,10,2),slope=face(21,10,2);
    check(((source.z>>16u)==(slope.z&65535u))&&((slope.z&65535u)>(slope.z>>16u))&&(slope.z>>16u)<65535u,"free flow still slopes and agrees at shared edge");
    check(face(24,10,2).w==0xdfffdfffu,"free source sits 1/8 below a full block");
    auto lava=face(26,10,4);
    check((lava.y&0x8000u)!=0u&&lava.w==0xffffffffu&&(lava.x&(1u<<27u))==0u,"lava retains its material and a joined shaft");
    auto edgeView=glm::lookAt(glm::vec3(35,34,39),glm::vec3(31,31,31),glm::vec3(0,1,0));
    r.render_chunks(chunks,0,edgeView,projection,1.f,false,{},glm::vec3(35,34,39),glm::vec3(.16f,.18f,.21f),glm::vec3(.35f,.85f,.25f),false);
    glFinish();
    quads.clear();
    assert(r.debug_gpu_section_quads({0,0,0},3,quads,3));
    auto edge=face(31,31,2,31);
    check((edge.w>>16u)==65535u&&(edge.w&65535u)<65535u,
          "three-axis halo preserves just the touched corner at a vertical join");
    // Read real generated records (not vertices derived from a CPU mock).
    // GPU atomics make record order nondeterministic; sort complete raw records.
    std::ofstream out(argv[1],std::ios::binary);
    assert(out.good());
    const auto write=[&](uint32_t v){out.write(reinterpret_cast<const char*>(&v),sizeof(v));};
    size_t waterlogged=0,records=0;
    for(uint32_t kind=0;kind<4;++kind)for(int sec=0;sec<4;++sec){
        quads.clear();
        assert(r.debug_gpu_section_quads({0,0,0},sec,quads,kind));
        std::sort(quads.begin(),quads.end(),[](auto a,auto b){
            return std::tie(a.x,a.y,a.z,a.w)<std::tie(b.x,b.y,b.z,b.w);
        });
        write(kind);write(sec);write(quads.size());records+=quads.size();
        for(const auto& q:quads){
            write(q.x);write(q.y);write(q.z);write(q.w);
            if(kind==3&&(q.y&(1u<<21u)))++waterlogged;
        }
    }
    check(waterlogged>=10,"waterlogged boxes actually emitted by shape compute");
    check(records>50,"non-empty mixed GL geometry");
    assert(glGetError()==GL_NO_ERROR && out.good());
    std::cout<<"GPU_RECORDS "<<records<<" WATERLOGGED "<<waterlogged<<" GL "<<glGetString(GL_RENDERER)<<std::endl;
    return errors?1:0;
}
