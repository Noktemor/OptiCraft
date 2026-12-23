#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Types.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <iostream>
int main(){
    if(!Atlas_Registry::get_instance().load_all("assets/atlases",false))return 99;
    (void)Block_Registry::get_instance();
    World_File file("worlds/autotest/world.json"); World_Settings st;
    st.name="ORGASM actual gameplay route";st.dimension="overworld";st.generation_folder="Classic";st.generation_algorithm=9;st.seed=31337;
    st.game_mode="survival";st.has_player_position=true;st.player_x=16;st.player_y=90;st.player_z=16;
    if(!file.save(st))return 2;
    const auto folder=get_dimension_info(Dimension_Id::Overworld).storage_key("Classic");
    Chunk_Block_Grid floor;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)floor.set(x,25,z,Block_Types::Stone);
    // Default Camera yaw -90 = north. W/S travel route extends 8000 blocks.
    for(int z=-260;z<=2;++z)if(!file.save_chunk(0,2,z,folder,floor))return 3;
    if(!file.flush_chunks(folder))return 4;
    std::cout<<"seeded 263 floor sections, start (16,90,16), north/south route"<<std::endl;
}
