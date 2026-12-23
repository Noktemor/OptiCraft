// A real saved reef for running both renderers from the normal game entry point.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include <array>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

using B=Block_Types;
static B reef(int x,int y,int z){
    constexpr int surface=17;
    const int r=std::abs(x-16);
    const int floor=6+(r>8?1:0)+(r>14?2:0);
    if(y<floor)return B::Stone;
    if(y==floor){
        if((x*43+(z+64)*19+x*z)%11==0)return B::Gravel;
        return B::Sand;
    }
    if(y>surface)return B::Air;
    // Two broken rows of pillars and lanterns provide known distance markers.
    for(const int nz:{22,9,-6,-16,-25}){
        const int h=nz==22?6:((nz+32)%3)+5;
        for(const int nx:{9,22})if(std::abs(x-nx)<=1 && std::abs(z-nz)<=1){
            if(y<=floor+1)return B::Dark_Prismarine;
            if(y<=floor+h){
                if(y==floor+h&&x==nx&&z==nz)return B::Sea_Lantern;
                if(x==nx||z==nz||y==floor+h-1)return B::Prismarine_Bricks;
                if(y<floor+h-2)return B::Prismarine;
            }
        }
    }
    if(y==floor+1 && r>3 && r<16){
        const int seed=((x+32)*67+(z+64)*13+x*z)%47;
        if(seed==1)return B::Coral_Branch;
        if(seed==9)return B::Coral_Tube;
        if(seed==15)return B::Coral_Brain;
        if(seed%7==0)return B::Sea_Grass;
    }
    if(y<=floor+4&&r>=9&&(x*9+z*11)%23==0)return B::Kelp;
    return B::Water;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path dest(argv[1]);
    std::filesystem::create_directories(dest);
    World_File world(dest/"world.json");
    World_Settings st;st.name="Reef optics";st.seed=31337;st.generation_algorithm=6;
    st.dimension="superflat";st.biome="Plains";st.game_mode="spectator";
    st.has_player_position=true;st.player_x=16.0f;st.player_y=10.6f;st.player_z=28.0f;
    assert(world.save(st));
    for(int cz=-2;cz<=1;++cz)for(int cx=-1;cx<=1;++cx){
        Chunk_Block_Grid grid;
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)
            grid.set(x,y,z,reef(x+32*cx,y,z+32*cz));
        assert(world.save_chunk(cx,0,cz,"superflat_Classic",grid));
    }
    assert(world.flush_chunks("superflat_Classic"));
    std::cout<<"PASS saved sand, coral and underwater ruins with near and far markers.\n";
}
