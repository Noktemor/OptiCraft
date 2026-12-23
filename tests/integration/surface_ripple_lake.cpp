// Reproducible live lake for both game renderers. It straddles X/Z chunk edges.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include <array>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
using B=Block_Types;
namespace{
constexpr int pool_y=7;
float basin(int x,int z){
    const float edge=.055f*std::sin(float(x)*.39f)*std::cos(float(z)*.33f);
    return std::hypot((float(x)-16.f)/17.3f,(float(z)-10.f)/22.8f)+edge;
}
int land(int x,int z){
    const float edge=basin(x,z);
    if(edge<1.f)return edge<.80f?4:6;
    const float north=std::max(0.f,12.f-std::hypot(float(x)-5.f,(float(z)+22.f)*.70f));
    const float east=std::max(0.f,9.f-std::hypot(float(x)-47.f,(float(z)-3.f)*.65f));
    return 8+int((1.f-std::exp(-std::max(0.f,edge-1.f)*2.8f))*2.8f+north+east+
        (edge>1.21f?std::sin(x*.29f+z*.20f)*1.5f:0.f));
}
constexpr std::array<glm::ivec2,19> trees{{{0,18},{0,29},{-4,13},{-5,3},{-4,-7},{2,-15},{10,-19},{18,-15},
    {20,-19},{28,-13},{33,-11},{38,-14},{37,-3},{35,7},{37,17},{39,26},{4,34},{31,31},{40,5}}};
}
int main(int argc,char** argv){
    assert((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path dest(argv[1]);
    std::filesystem::create_directories(dest);
    World_File world(dest/"world.json");
    World_Settings st;st.name="Quiet lake";st.seed=31337;st.generation_algorithm=6;
    st.dimension="overworld";st.game_mode="spectator";st.day_time=.25;
    if(argc==3){st.day_count=std::stoi(argv[2]);st.day_time=.63f;}
    st.has_player_position=true;st.player_x=15.5f;st.player_y=108.6f;st.player_z=30.4f;
    assert(world.save(st));
    for(int cz=-1;cz<=1;++cz)for(int cx=-1;cx<=1;++cx){
        Chunk_Block_Grid grid;
        const auto set=[&](int x,int y,int z,B b){
            if(x>=32*cx&&x<32*(cx+1)&&z>=32*cz&&z<32*(cz+1)&&y>=0&&y<32)
                grid.set(x-32*cx,y,z-32*cz,b);
        };
        for(int x=32*cx;x<32*(cx+1);++x)for(int z=32*cz;z<32*(cz+1);++z){
            const int h=land(x,z);
            const float edge=basin(x,z);
            for(int y=0;y<=h;++y){
                const B surface=edge<1.055f?B::Sand:h>15?B::Stone:B::Grass;
                set(x,y,z,y==h?surface:y+2>=h?B::Dirt:B::Stone);
            }
            for(int y=h+1;y<=pool_y;++y)set(x,y,z,B::Water);
            if(edge>1.07f&&h<=15&&(x*11+z*7+x*z)%19==0)
                set(x,h+1,z,(z%3==0)?B::Fern:B::Tall_Grass);
        }
        for(const auto p:trees){
            const int h=land(p.x,p.y),trunk=4+std::abs(p.x+p.y)%5;
            if(h<=pool_y)continue;
            const bool birch=(p.x+p.y)%6==0;
            for(int j=1;j<=trunk;++j)set(p.x,h+j,p.y,birch?B::Birch_Log:B::Spruce_Log);
            for(int j=2;j<=trunk+1;++j){
                const int r=j==trunk+1?0:j==trunk?1:j%2==0?2:1;
                for(int ox=-r;ox<=r;++ox)for(int oz=-r;oz<=r;++oz)
                    if(std::abs(ox)+std::abs(oz)<=r+1&&(ox||oz||j>trunk))
                        set(p.x+ox,h+j,p.y+oz,birch?B::Birch_Leaves:B::Spruce_Leaves);
            }
        }
        assert(world.save_chunk(cx,3,cz,"Classic",grid));
    }
    assert(world.flush_chunks("Classic"));
    std::cout<<"PASS saved continuous quiet water and planted banks across chunk boundaries.\n";
}
