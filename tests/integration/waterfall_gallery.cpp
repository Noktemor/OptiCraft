// Save a real stone gallery, pool and falls crossing a vertical chunk boundary.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

using B=Block_Types;
static B landscape(int x,int y,int z){
    const int groove=std::abs(x-15);
    if(z==15&&groove<=1&&y>=23&&y<=36)return B::Water;
    // A shallower, non-falling strip beside the real column at its foot.
    if(z==15&&x==17&&y==24)return B::Water;
    if(y==23&&z>=15&&z<=25&&x>=7&&x<=23)return B::Water;
    if(y==22 && x>=7&&x<=23&&z>=15&&z<=25)return B::Gravel;
    if(z>=15&&z<=20&&groove>4&&y<25+(x+z)%3)return B::Mossy_Stone;
    const int cliff=35+int(3*std::sin(x*.18))+(groove>8?3:0);
    const int wall=14-(groove>2?(x+32)%3:0)+((y+64)*5%9==1&&groove>5);
    const bool solid=y<23|| (z<=wall&&y<=cliff) ||
        (groove>10&&z<24&&y<=31+(x+32)%5) || (x==17&&z==15&&y==23);
    if(!solid)return B::Air;
    const int n=((x+32)*19+y*37+(z+32)*43+x*y)%41;
    if(y>=23&&n==4)return B::Iron_Ore;
    if(n<7)return B::Mossy_Stone;
    if(n<16)return B::Cobblestone;
    return B::Stone;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path dest(argv[1]);
    std::filesystem::create_directories(dest);
    World_File world(dest/"world.json");
    World_Settings st;st.name="Falling water gallery";st.seed=31337;st.generation_algorithm=6;
    st.dimension="superflat";st.biome="Plains";st.game_mode="spectator";
    st.has_player_position=true;st.player_x=15.5f;st.player_y=27.1f;st.player_z=27.5f;
    assert(world.save(st));
    for(int cy=0;cy<=1;++cy)for(int cz=0;cz<=1;++cz)for(int cx=-1;cx<=1;++cx){
        Chunk_Block_Grid grid;
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            const int wx=x+32*cx,wy=y+32*cy,wz=z+32*cz;
            const B b=landscape(wx,wy,wz);
            grid.set(x,y,z,b);
            if(b==B::Water&&wz==15&&wy>=24&&wy<36){
                if(std::abs(wx-15)<=1)grid.set_meta(x,y,z,8u);
                else if(wx==17)grid.set_meta(x,y,z,5u);
            }
        }
        assert(world.save_chunk(cx,cy,cz,"superflat_Classic",grid));
    }
    assert(world.flush_chunks("superflat_Classic"));
    std::cout<<"PASS saved pool and three-block-wide waterfall crossing y=32.\n";
}
