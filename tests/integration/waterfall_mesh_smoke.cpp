// OpenGL integration smoke. Link against the game objects in place of main.cpp;
// run from the OptiCraft directory with a GL 4.3 context (e.g. Xvfb/llvmpipe).
// Arguments: destination for the rendered PPM; optionally --baseline for the archived shaders.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#include "world/fluids/Waterlogged.h"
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
    assert((argc==2||argc==3)&&glfwInit());
    const bool baseline=argc==3;
    const uint32_t cap=baseline?65535u:57343u, packedCap=cap|(cap<<16u);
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
    stone(25,10,14); // same-Y shoreline (the solid rim must stand above the water)
    liquid(25,9,9,0,B::Kelp); liquid(27,9,9,0,B::Coral_Tube);
    liquid(22,9,9,8); // an exposed falling lip
    liquid(20,12,14,0,B::Lava); // lava is unchanged
    liquid(25,10,4,0); liquid(25,11,4,128,B::Nether_Brick_Fence);
    liquid(31,9,5,0); // a coral source just across the X chunk face
    liquid(3,11,6,128,B::Oak_Slab);
    liquid(6,11,6,128,B::Oak_Stairs);
    liquid(9,11,6,128,B::Nether_Brick_Fence);
    liquid(13,11,6,128,B::Nether_Brick_Fence);
    liquid(13,12,6,8);
    liquid(15,11,6,160,B::Oak_Slab);
    // Submerged shapes must meet the top water layer without a hidden crack.

    // Crossed flora uses its own stream; the water is the same surface as an ordinary neighbour.
    for(int i=0;i<7;++i)liquid(10+i,9,19,i==0?8:i==6?4:0,B(182+i));
    liquid(9,9,19,0); liquid(10,10,19,8);
    // Lava uses the same geometry, but retains its separate material.
    liquid(26,11,14,0,B::Lava); liquid(26,10,14,8,B::Lava); liquid(27,10,14,6,B::Lava);
    // Test the far top corner, where "above" can lie across X, Y and Z
    // simultaneously. The lower diagonal water sample has water above it.
    liquid(31,31,31,4);
    const auto neighbor=[](int x,int y,int z) {
        if(x==32&&y==9&&z==5)return B::Coral_Fan;
        return x==32&&z==32&&(y==31||y==32)?B::Water:B::Air;
    };
    const auto neighborMeta=[](int x,int y,int z)->uint8_t {return x==32&&y==9&&z==5?0:4;};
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
    std::vector<uint8_t> pix(size_t(W)*H*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pix.data());
    assert(glGetError()==GL_NO_ERROR);
    std::ofstream out(argv[1],std::ios::binary);out<<"P6\n"<<W<<' '<<H<<"\n255\n";
    for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pix.data()+size_t(y)*W*3),W*3);
    out.close();
    std::vector<glm::uvec4> flora;
    assert(r.debug_gpu_section_quads({0,0,0},1,flora,2));
    for(unsigned i=0;i<7;++i){
        int sprites=0,interior=0;
        for(auto q:flora)if((q.x&31u)==10+i&&((q.x>>5u)&31u)==9u&&((q.x>>10u)&31u)==19u)++sprites;
        for(auto q:quads)if((q.x&31u)==10+i&&((q.x>>5u)&31u)==9u&&((q.x>>10u)&31u)==19u){
            const auto f=(q.x>>15u)&7u;
            interior+=f==1u||(f==0u&&i<6u)||(f==2u&&i==0u);
        }
        assert(sprites==2&&interior==0);
        const auto aq=face(10+i,9,4,19);
        assert(((aq.x>>27u)&1u)==unsigned(i==0));
        if(i==0)assert(aq.w==0xffffffffu);
        if(i==6)assert((aq.w>>16)<65535u);
    }
    std::cout<<"PASS all seven submerged sprites plus water; falling, slopes, no interior faces"<<std::endl;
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
    auto bank=face(24,10,2);
    check(bank.z==packedCap&&bank.w==packedCap,"flat source against full-height stone bank");
    check(face(25,9,2,9).w==packedCap&&face(27,9,2,9).w==packedCap,"kelp/coral share the free waterline");
    check(face(22,9,2,9).w==packedCap,"falling lip free surface");
    check(face(31,9,2,5).w==packedCap,"edge waterline at X chunk boundary");
    check(face(25,10,4,4).w==(baseline?packedCap:0xffffffffu),"water directly below wet fence joins it");
    check(face(20,12,2).w==0xffffffffu,"lava surface unchanged");
    for(const unsigned x:{3u,6u,9u,13u,15u}){
        const unsigned expected=x==15?32:x==13?unsigned(baseline?63:64):
            baseline?(x==9?63u:64u):56u;
        unsigned sides=0,tops=0;
        for(const auto q:quads)if((q.x&31u)==x&&((q.x>>5u)&31u)==11u&&((q.x>>10u)&31u)==6u){
            const auto f=(q.x>>15u)&7u;
            if(f==3u)continue;
            check((q.y&(1u<<21u))!=0u && (q.w&127u)==expected,"wet shape clips water at expected height");
            sides+=f!=2u; tops+=f==2u;
        }
        check(sides>0 && (tops>0)==(x!=13&&x!=15),"wet shape side/top faces render only where exposed");
    }
    std::cout<<"GL free U16="<<cap<<", delta blocks="<<(1.-float(cap)/65535.)<<std::endl;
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
    return errors?1:0;
}
